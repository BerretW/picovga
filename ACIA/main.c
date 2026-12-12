#include "acia.h"

#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "pico/util/queue.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "hardware/vreg.h"
#include "tusb.h"

#include "bus.pio.h"

#include <stddef.h>

enum {
    PIN_D0 = 0,
    PIN_A0 = 8,
    PIN_MEM_R = 11,
    PIN_CS = 12,
    PIN_MEM_W = 13,
    PIN_RESET = 29,
    SM_READ = 0,
    SM_READ_EVENT = 1,
    SM_WRITE = 2,
    BUFFER_SIZE = 256,
    READ_EVENT_COUNT = 256
};

_Static_assert(SM_READ == 0 && SM_READ_EVENT == 1 &&
               offsetof(pio_hw_t, txf) % 8 == 0,
               "DMA response ring requires adjacent, aligned PIO TX FIFOs");

static queue_t usb_to_bus;
static queue_t bus_to_usb;
static volatile bool usb_connected;
static volatile uint32_t __attribute__((aligned(16))) read_regs[4];
// Both PIO state machines receive the same atomic register snapshot.
static volatile uint32_t read_snapshot;
static volatile uint32_t __attribute__((aligned(1024))) read_events[READ_EVENT_COUNT];
static const uint32_t event_transfer_count = 1;
static int event_dma;
static acia_t acia;

static void sync_registers(void)
{
    for (uint8_t reg = 0; reg < 4; ++reg) {
        read_regs[reg] = acia_read_word(&acia, reg);
    }
}

static void init_bus(void)
{
    PIO pio = pio0;
    for (uint pin = PIN_D0; pin < PIN_D0 + 8; ++pin) {
        pio_gpio_init(pio, pin);
        gpio_set_drive_strength(pin, GPIO_DRIVE_STRENGTH_4MA);
        gpio_pull_down(pin);
    }
    for (uint pin = PIN_A0; pin < PIN_A0 + 2; ++pin) {
        gpio_init(pin);
        gpio_set_dir(pin, GPIO_IN);
        gpio_pull_down(pin);
    }
    const uint controls[] = {PIN_MEM_R, PIN_CS, PIN_MEM_W, PIN_RESET};
    for (uint i = 0; i < count_of(controls); ++i) {
        gpio_init(controls[i]);
        gpio_set_dir(controls[i], GPIO_IN);
        gpio_pull_up(controls[i]);
    }

    uint read_offset = pio_add_program(pio, &acia_read_program);
    pio_sm_config read_cfg = acia_read_program_get_default_config(read_offset);
    sm_config_set_in_pins(&read_cfg, PIN_A0);
    sm_config_set_in_shift(&read_cfg, false, true, 32);
    sm_config_set_out_pins(&read_cfg, PIN_D0, 8);
    sm_config_set_out_shift(&read_cfg, true, false, 32);
    sm_config_set_jmp_pin(&read_cfg, PIN_CS);
    sm_config_set_clkdiv(&read_cfg, 1.0f);
    pio_sm_set_consecutive_pindirs(pio, SM_READ, PIN_D0, 8, false);
    pio->input_sync_bypass |= 1u << PIN_MEM_R;
    pio_sm_init(pio, SM_READ, read_offset, &read_cfg);
    pio_sm_put_blocking(pio, SM_READ, (uint32_t)(uintptr_t)read_regs >> 4);
    pio_sm_exec(pio, SM_READ, pio_encode_pull(false, true));
    pio_sm_exec(pio, SM_READ, pio_encode_mov(pio_x, pio_osr));
    pio_sm_exec(pio, SM_READ, pio_encode_mov(pio_osr, pio_null));

    int address_dma = dma_claim_unused_channel(true);
    int snapshot_dma = dma_claim_unused_channel(true);
    int data_dma = dma_claim_unused_channel(true);
    event_dma = dma_claim_unused_channel(true);
    int event_rearm_dma = dma_claim_unused_channel(true);

    uint event_offset = pio_add_program(pio, &acia_read_event_program);
    pio_sm_config event_sm_cfg = acia_read_event_program_get_default_config(event_offset);
    sm_config_set_out_shift(&event_sm_cfg, true, false, 32);
    sm_config_set_clkdiv(&event_sm_cfg, 1.0f);
    pio_sm_init(pio, SM_READ_EVENT, event_offset, &event_sm_cfg);

    dma_channel_config rearm_cfg = dma_channel_get_default_config(event_rearm_dma);
    channel_config_set_transfer_data_size(&rearm_cfg, DMA_SIZE_32);
    channel_config_set_read_increment(&rearm_cfg, false);
    channel_config_set_write_increment(&rearm_cfg, false);
    channel_config_set_high_priority(&rearm_cfg, true);
    dma_channel_configure(event_rearm_dma, &rearm_cfg,
                          &dma_hw->ch[event_dma].al1_transfer_count_trig,
                          &event_transfer_count, 1, false);

    dma_channel_config event_cfg = dma_channel_get_default_config(event_dma);
    channel_config_set_transfer_data_size(&event_cfg, DMA_SIZE_32);
    channel_config_set_read_increment(&event_cfg, false);
    channel_config_set_write_increment(&event_cfg, true);
    channel_config_set_ring(&event_cfg, true, 10);
    channel_config_set_dreq(&event_cfg, pio_get_dreq(pio, SM_READ_EVENT, false));
    channel_config_set_chain_to(&event_cfg, event_rearm_dma);
    channel_config_set_high_priority(&event_cfg, true);
    dma_channel_configure(event_dma, &event_cfg, read_events,
                          &pio->rxf[SM_READ_EVENT], 1, true);

    dma_channel_config data_cfg = dma_channel_get_default_config(data_dma);
    channel_config_set_transfer_data_size(&data_cfg, DMA_SIZE_32);
    channel_config_set_read_increment(&data_cfg, false);
    channel_config_set_write_increment(&data_cfg, true);
    // The aligned TX FIFO pair receives two copies of the same snapshot.
    channel_config_set_ring(&data_cfg, true, 3);
    channel_config_set_chain_to(&data_cfg, address_dma);
    channel_config_set_high_priority(&data_cfg, true);
    dma_channel_configure(data_dma, &data_cfg, &pio->txf[SM_READ],
                          &read_snapshot, 2, false);

    dma_channel_config snapshot_cfg = dma_channel_get_default_config(snapshot_dma);
    channel_config_set_transfer_data_size(&snapshot_cfg, DMA_SIZE_32);
    channel_config_set_read_increment(&snapshot_cfg, false);
    channel_config_set_write_increment(&snapshot_cfg, false);
    channel_config_set_chain_to(&snapshot_cfg, data_dma);
    channel_config_set_high_priority(&snapshot_cfg, true);
    dma_channel_configure(snapshot_dma, &snapshot_cfg, &read_snapshot,
                          read_regs, 1, false);

    dma_channel_config address_cfg = dma_channel_get_default_config(address_dma);
    channel_config_set_transfer_data_size(&address_cfg, DMA_SIZE_32);
    channel_config_set_read_increment(&address_cfg, false);
    channel_config_set_write_increment(&address_cfg, false);
    channel_config_set_dreq(&address_cfg, pio_get_dreq(pio, SM_READ, false));
    channel_config_set_high_priority(&address_cfg, true);
    dma_channel_configure(address_dma, &address_cfg,
                          &dma_hw->ch[snapshot_dma].al3_read_addr_trig,
                          &pio->rxf[SM_READ], 1, true);

    uint write_offset = pio_add_program(pio, &acia_write_program);
    pio_sm_config write_cfg = acia_write_program_get_default_config(write_offset);
    sm_config_set_in_pins(&write_cfg, PIN_D0);
    sm_config_set_in_shift(&write_cfg, false, true, 14);
    sm_config_set_jmp_pin(&write_cfg, PIN_CS);
    sm_config_set_fifo_join(&write_cfg, PIO_FIFO_JOIN_RX);
    sm_config_set_clkdiv(&write_cfg, 1.0f);
    pio_sm_init(pio, SM_WRITE, write_offset, &write_cfg);

    pio_enable_sm_mask_in_sync(pio, (1u << SM_READ) |
                                   (1u << SM_READ_EVENT) |
                                   (1u << SM_WRITE));
}

static void bus_core(void)
{
    bool in_reset = false;
    uint event_index = 0;
    init_bus();

    while (true) {
        if (!gpio_get(PIN_RESET)) {
            if (!in_reset) {
                in_reset = true;
                acia_reset(&acia);
                while (queue_try_remove(&usb_to_bus, NULL)) {}
                while (queue_try_remove(&bus_to_usb, NULL)) {}
                sync_registers();
            }
            event_index = (dma_hw->ch[event_dma].write_addr -
                           (uintptr_t)read_events) / sizeof(read_events[0]);
            while (!pio_sm_is_rx_fifo_empty(pio0, SM_WRITE))
                (void)pio_sm_get(pio0, SM_WRITE);
            continue;
        }
        in_reset = false;

        uint event_write = (dma_hw->ch[event_dma].write_addr -
                            (uintptr_t)read_events) / sizeof(read_events[0]);
        if (event_index != event_write) {
            uint8_t tag = (uint8_t)read_events[event_index];
            event_index = (event_index + 1u) % READ_EVENT_COUNT;
            acia_read_complete(&acia, tag);
            sync_registers();
        }
        if (!pio_sm_is_rx_fifo_empty(pio0, SM_WRITE)) {
            uint32_t raw = pio_sm_get(pio0, SM_WRITE);
            if (!(raw & (1u << PIN_CS)) &&
                !(raw & (1u << PIN_MEM_W)) &&
                (raw & (1u << PIN_MEM_R))) {
                uint8_t reg = (raw >> PIN_A0) & 3u;
                uint8_t value = raw & 0xffu;
                if (reg == ACIA_DATA) {
                    if (!queue_try_add(&bus_to_usb, &value))
                        acia.status |= ACIA_STATUS_OVERRUN;
                } else {
                    acia_write(&acia, reg, value);
                }
                acia_set_tx_ready(&acia, !queue_is_full(&bus_to_usb));
                sync_registers();
            }
        }

        uint8_t value;
        if (!(acia.status & ACIA_STATUS_RDRF) &&
            queue_try_remove(&usb_to_bus, &value)) {
            (void)acia_receive(&acia, value);
        }
        acia_set_connected(&acia, usb_connected);
        acia_set_tx_ready(&acia, !queue_is_full(&bus_to_usb));
        sync_registers();
    }
}

int main(void)
{
    vreg_set_voltage(VREG_VOLTAGE_1_15);
    sleep_ms(1);
    set_sys_clock_khz(252000, true);
    if (!queue_init(&usb_to_bus, sizeof(uint8_t), BUFFER_SIZE) ||
        !queue_init(&bus_to_usb, sizeof(uint8_t), BUFFER_SIZE)) {
        panic("ACIA queue allocation failed");
    }
    acia_init(&acia);
    sync_registers();
    if (!tusb_init()) {
        panic("USB initialization failed");
    }
    multicore_launch_core1(bus_core);

    while (true) {
        tud_task();
        usb_connected = tud_cdc_connected();
        if (usb_connected) {
            if (tud_cdc_available() && !queue_is_full(&usb_to_bus)) {
                uint8_t value;
                if (tud_cdc_read(&value, 1) == 1 &&
                    !queue_try_add(&usb_to_bus, &value)) {
                    panic("ACIA RX queue unexpectedly full");
                }
            }
            if (tud_cdc_write_available()) {
                uint8_t value;
                if (queue_try_remove(&bus_to_usb, &value)) {
                    if (tud_cdc_write(&value, 1) != 1)
                        panic("ACIA USB write failed");
                    tud_cdc_write_flush();
                }
            }
        }
    }
}
