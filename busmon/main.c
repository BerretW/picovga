#include <stdio.h>
#include <stdbool.h>
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "hardware/pio.h"
#include "hardware/sync.h"
#include "bus_mon.pio.h"

#define PIN_D0      0   // GP0..GP7
#define PIN_A0      8   // GP8..GP11
#define PIN_CS      12  // /CS
#define PIN_MEM_W   13  // /MEM_W
#define PIN_RESET   29  // /RESET

// Lock-free kruhovy buffer mezi Core 1 (rychly odposlech) a Core 0 (USB printf)
#define RB_SIZE     4096
#define RB_MASK     (RB_SIZE - 1)

#define EV_FLAG_RESET  0x8000u

typedef struct {
    uint32_t ts_us;
    uint16_t raw; // bity 0..12 = GP0..GP12, bit 15 = RESET zmena
} bus_event_t;

static volatile bus_event_t rb[RB_SIZE];
static volatile uint32_t rb_head = 0;
static volatile uint32_t rb_tail = 0;
static volatile uint32_t dropped_cnt = 0;

static PIO bus_pio = pio0;
static const uint sm_cs  = 0;
static const uint sm_all = 1;

typedef enum {
    MODE_CS_ONLY = 0,
    MODE_ALL_WRITES,
    MODE_WATCH_PINS
} mon_mode_t;

static volatile mon_mode_t cur_mode = MODE_CS_ONLY;
static volatile bool paused = false;

static inline void rb_push(uint16_t raw) {
    uint32_t next = (rb_head + 1) & RB_MASK;
    if (next != rb_tail) {
        rb[rb_head].ts_us = time_us_32();
        rb[rb_head].raw   = raw;
        __dmb();
        rb_head = next;
    } else {
        dropped_cnt++;
    }
}

// --- CORE 1: Vyprazdnovani PIO FIFO + sledovani /RESET ---
static void core1_capture_main(void) {
    bool last_rst = gpio_get(PIN_RESET);

    while (true) {
        // Sledovani /RESET
        bool rst = gpio_get(PIN_RESET);
        if (rst != last_rst) {
            last_rst = rst;
            rb_push(EV_FLAG_RESET | (rst ? 1u : 0u));
        }

        // Vyber aktivniho PIO automatu podle rezimu
        if (cur_mode == MODE_CS_ONLY) {
            while (!pio_sm_is_rx_fifo_empty(bus_pio, sm_cs)) {
                uint16_t raw = (uint16_t)(pio_sm_get(bus_pio, sm_cs) & 0x1FFFu);
                if (!paused) rb_push(raw);
            }
        } else if (cur_mode == MODE_ALL_WRITES) {
            while (!pio_sm_is_rx_fifo_empty(bus_pio, sm_all)) {
                uint16_t raw = (uint16_t)(pio_sm_get(bus_pio, sm_all) & 0x1FFFu);
                if (!paused) rb_push(raw);
            }
        } else {
            tight_loop_contents();
        }
    }
}

static void print_help(void) {
    printf("\r\n=== RP2040-ZERO 65C02 BUS MONITOR ===\r\n");
    printf(" [1] Zapisy pouze pro nas (/CS=0 & /MEM_W=0)\r\n");
    printf(" [2] Vsechny zapisy na sbernici (/MEM_W=0)\r\n");
    printf(" [w] Watch - zivy vypis pri zmene pinu (pro krokovani)\r\n");
    printf(" [s] Snapshot - aktualni stav vsech pinu\r\n");
    printf(" [p] Pauza / Pokracovat\r\n");
    printf(" [c] Vymazat buffer a citace\r\n");
    printf(" [h] Tato napoveda\r\n");
    printf("=====================================\r\n\r\n");
}

static void print_snapshot(uint32_t g) {
    uint8_t d   = (uint8_t)(g & 0xFF);
    uint8_t a   = (uint8_t)((g >> 8) & 0x0F);
    uint8_t cs  = (g >> PIN_CS) & 1;
    uint8_t w   = (g >> PIN_MEM_W) & 1;
    uint8_t rst = (g >> PIN_RESET) & 1;
    char ch = (d >= 0x20 && d <= 0x7E) ? (char)d : '.';

    printf("PINS: /CS=%u /W=%u /RST=%u | A=0x%X (", cs, w, rst, a);
    for (int i = 3; i >= 0; i--) putchar((a & (1 << i)) ? '1' : '0');
    printf(") | D=0x%02X ('%c' ", d, ch);
    for (int i = 7; i >= 0; i--) putchar((d & (1 << i)) ? '1' : '0');
    printf(")\r\n");
}

static void set_capture_mode(mon_mode_t m) {
    pio_sm_set_enabled(bus_pio, sm_cs, false);
    pio_sm_set_enabled(bus_pio, sm_all, false);
    pio_sm_clear_fifos(bus_pio, sm_cs);
    pio_sm_clear_fifos(bus_pio, sm_all);

    cur_mode = m;
    rb_tail = rb_head; // zahod stare udalosti po prepnuti

    if (m == MODE_CS_ONLY) {
        pio_sm_restart(bus_pio, sm_cs);
        pio_sm_set_enabled(bus_pio, sm_cs, true);
        printf(">> Rezim: Zapisy na /CS=0 (/DEV_2)\r\n");
    } else if (m == MODE_ALL_WRITES) {
        pio_sm_restart(bus_pio, sm_all);
        pio_sm_set_enabled(bus_pio, sm_all, true);
        printf(">> Rezim: Vsechny zapisy (/MEM_W=0)\r\n");
    } else {
        printf(">> Rezim: WATCH (zmeny pinu v realnem case)\r\n");
    }
}

int main(void) {
    stdio_init_all();

    // Konfigurace vstupnich pinu
    for (int i = 0; i < 8; i++) {
        gpio_init(PIN_D0 + i);
        gpio_set_dir(PIN_D0 + i, GPIO_IN);
        gpio_pull_down(PIN_D0 + i);
    }
    for (int i = 0; i < 4; i++) {
        gpio_init(PIN_A0 + i);
        gpio_set_dir(PIN_A0 + i, GPIO_IN);
        gpio_pull_down(PIN_A0 + i);
    }
    const uint ctrl_pins[] = {PIN_CS, PIN_MEM_W, PIN_RESET};
    for (int i = 0; i < 3; i++) {
        gpio_init(ctrl_pins[i]);
        gpio_set_dir(ctrl_pins[i], GPIO_IN);
        gpio_pull_up(ctrl_pins[i]);
    }

    // Inicializace PIO0 pro oba automaty
    uint off_cs = pio_add_program(bus_pio, &bus_mon_cs_program);
    pio_sm_config c_cs = bus_mon_cs_program_get_default_config(off_cs);
    sm_config_set_in_pins(&c_cs, PIN_D0);
    sm_config_set_jmp_pin(&c_cs, PIN_CS);
    sm_config_set_in_shift(&c_cs, false, true, 13);
    sm_config_set_fifo_join(&c_cs, PIO_FIFO_JOIN_RX);
    pio_sm_init(bus_pio, sm_cs, off_cs, &c_cs);

    uint off_all = pio_add_program(bus_pio, &bus_mon_all_program);
    pio_sm_config c_all = bus_mon_all_program_get_default_config(off_all);
    sm_config_set_in_pins(&c_all, PIN_D0);
    sm_config_set_in_shift(&c_all, false, true, 13);
    sm_config_set_fifo_join(&c_all, PIO_FIFO_JOIN_RX);
    pio_sm_init(bus_pio, sm_all, off_all, &c_all);

    multicore_launch_core1(core1_capture_main);
    set_capture_mode(MODE_CS_ONLY);

    bool was_connected = false;
    uint32_t event_num = 0;
    uint32_t last_watch_pins = 0xFFFFFFFFu;
    uint32_t last_drop_report = 0;
    const uint32_t watch_mask = 0x3FFFu | (1u << PIN_RESET);

    while (true) {
        // Pri otevreni serioveho portu vypis napovedu
        bool connected = stdio_usb_connected();
        if (connected && !was_connected) {
            sleep_ms(100);
            print_help();
            print_snapshot(gpio_get_all());
        }
        was_connected = connected;

        // Prikazy z klavesnice terminálu
        int key = getchar_timeout_us(0);
        if (key != PICO_ERROR_TIMEOUT) {
            switch (key) {
                case '1': set_capture_mode(MODE_CS_ONLY); break;
                case '2': set_capture_mode(MODE_ALL_WRITES); break;
                case 'w':
                case 'W':
                    last_watch_pins = 0xFFFFFFFFu;
                    set_capture_mode(MODE_WATCH_PINS);
                    break;
                case 's':
                case 'S':
                    print_snapshot(gpio_get_all());
                    break;
                case 'p':
                case 'P':
                    paused = !paused;
                    printf(">> %s\r\n", paused ? "PAUZA" : "BEZI");
                    break;
                case 'c':
                case 'C':
                    rb_tail = rb_head;
                    event_num = 0;
                    dropped_cnt = 0;
                    last_drop_report = 0;
                    printf("\x1B[2J\x1B[H>> Vycisteno.\r\n");
                    break;
                case 'h':
                case 'H':
                case '?':
                    print_help();
                    break;
            }
        }

        // Watch mod (pro pomale krokovani)
        if (cur_mode == MODE_WATCH_PINS && !paused) {
            uint32_t g = gpio_get_all() & watch_mask;
            if (g != last_watch_pins) {
                last_watch_pins = g;
                printf("[%8lu.%03lu ms] ",
                       (unsigned long)(time_us_32() / 1000),
                       (unsigned long)(time_us_32() % 1000));
                print_snapshot(g);
            }
            continue;
        }

        // Vypis udalosti z kruhoveho bufferu
        if (rb_tail != rb_head) {
            __dmb();
            bus_event_t ev = rb[rb_tail];
            rb_tail = (rb_tail + 1) & RB_MASK;

            uint32_t ms = ev.ts_us / 1000;
            uint32_t us = ev.ts_us % 1000;

            if (ev.raw & EV_FLAG_RESET) {
                printf("[%7lu.%03lu ms] *** /RESET -> %s ***\r\n",
                       (unsigned long)ms, (unsigned long)us,
                       (ev.raw & 1u) ? "HIGH (RUN)" : "LOW (RESET)");
            } else {
                uint8_t d  = (uint8_t)(ev.raw & 0xFF);
                uint8_t a  = (uint8_t)((ev.raw >> 8) & 0x0F);
                uint8_t cs = (ev.raw >> PIN_CS) & 1;
                char ch = (d >= 0x20 && d <= 0x7E) ? (char)d : '.';

                printf("#%05lu [%7lu.%03lu ms] WR CS=%u A=0x%X D=0x%02X ('%c')\r\n",
                       (unsigned long)++event_num,
                       (unsigned long)ms, (unsigned long)us,
                       cs, a, d, ch);
            }
        } else if (dropped_cnt != last_drop_report) {
            printf("!! Pozor: ztraceno %lu udalosti (pretekl buffer)\r\n",
                   (unsigned long)(dropped_cnt - last_drop_report));
            last_drop_report = dropped_cnt;
        }
    }
}