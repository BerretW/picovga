#include "registers.h"

#include "video_memory.h"
#include "sprites.h"
#include "text_palette.h"
#include "layers.h"
#include "storage.h"
#include "../hardware/audio.h"
#include "../hardware/bus.h"
#include "../hardware/board.h"
#include "../config/board_config.h"

#include "hardware/dma.h"
#include "hardware/pio.h"
#include "pico/critical_section.h"

static RegisterState register_state = {
    .cursor_x = 0,
    .cursor_y = 0,
    .color = 0x02u,
    .control = 0x05u,
    .vram_address = 0,
    .vram_select_color = false,
    .frame_count = 0
};

static volatile uint32_t __attribute__((aligned(REGISTER_COUNT * sizeof(uint32_t)))) read_regs[REGISTER_COUNT] = {
    0xFF00u | STATUS_READY,
    0xFF00u,
    0xFF00u,
    0xFF00u | ' ',
    0xFF00u,
    0xFF00u,
    0xFF00u | 0x02u,
    0xFF00u | 0x05u
};

static critical_section_t read_regs_lock;
static uint8_t window_register; /* 0 = REG_VRAM_DATA shows VRAM */
#ifndef PICOVGA_RP2040
static bool pio_read_cache_enabled;

static void publish_cache_word(uint word)
{
    uint index = word * (REGISTER_COUNT / 4u);
    uint32_t packed = 0;
    for (uint i = 0; i < 4; ++i) packed = (packed << 8) | (uint8_t)read_regs[index + i];
    PIO_BUS_READ_BLOCK->rxf_putget[SM_BUS_READ][word] = packed;
}
#endif

static void store_locked(RegisterId reg, uint32_t value)
{
    read_regs[reg] = 0xFF00u | value;
#ifndef PICOVGA_RP2040
    if (pio_read_cache_enabled) {
        publish_cache_word((uint)reg / (REGISTER_COUNT / 4u));
    }
#endif
}

static void store_with_window_locked(RegisterId reg, uint32_t value)
{
    store_locked(reg, value);
    if (window_register && reg == window_register) store_locked(REG_VRAM_DATA, value);
}

static void registers_store_read(RegisterId reg, uint32_t value)
{
    critical_section_enter_blocking(&read_regs_lock);
    store_with_window_locked(reg, value);
    critical_section_exit(&read_regs_lock);
}

#ifndef PICOVGA_RP2040
void registers_enable_pio_read_cache(void)
{
    critical_section_enter_blocking(&read_regs_lock);
    for (uint word = 0; word < 4; ++word) publish_cache_word(word);
    pio_read_cache_enabled = true;
    critical_section_exit(&read_regs_lock);
}
#endif

void registers_open_window(uint8_t register_id)
{
    if (register_id < REG_SPR_ID || register_id > REG_API_ID) return;
    window_register = register_id;
    registers_store_read(REG_VRAM_DATA, (uint8_t)read_regs[register_id]);
}

static uint8_t response_bank;
enum { API_ID = 0xA6, FENCE_FIRST = 0xF0, FENCE_LAST = 0xF1, FENCE_EXIT = 0xF2 };

static uint8_t response(void)
{
#ifndef PICOVGA_RP2040
    if (response_bank == TEXT80_CAPABILITY_BANK) return TEXT80_CAPABILITY_ID;
#endif
    if (response_bank == 10) return sprites_transform_status();
    if (response_bank == 11) return sprites_collision_status();
    if (response_bank == 9) return 0x53;
    if (response_bank == 8) return bus_rx_stalls();
    if (response_bank == 7) return audio_status();
    if (response_bank >= 4) return storage_response(response_bank);
    return layers_response(response_bank);
}

void registers_refresh_response(void)
{
    critical_section_enter_blocking(&read_regs_lock);
    uint8_t reply = response();
    if ((uint8_t)read_regs[REG_SPR_MAX_ID] != reply)
        store_with_window_locked(REG_SPR_MAX_ID, reply);
    critical_section_exit(&read_regs_lock);
}

void registers_poll_graphics(void)
{
    layers_step();
    registers_refresh_response();
}

void registers_poll_storage(void)
{
    if (storage_poll()) registers_refresh_response();
}

static void select_sprite(uint8_t id)
{
    uint32_t config = sprites_get_config(id);
    registers_store_read(REG_SPR_ID, id);
    registers_store_read(REG_SPR_X_LO, (uint8_t)config);
    registers_store_read(REG_SPR_X_HI, (config & SPRITE_X_MASK) >> 8);
    registers_store_read(REG_SPR_Y, (uint8_t)(config >> SPRITE_Y_SHIFT));
    registers_store_read(REG_SPR_VISIBLE, (config & SPRITE_ENABLED) != 0);
    registers_store_read(REG_SPR_APPLY_STATUS, SPR_OK);
}

void registers_init(void)
{
    critical_section_init(&read_regs_lock);
    window_register = 0;
    response_bank = 0;
#ifndef PICOVGA_RP2040
    pio_read_cache_enabled = false;
#endif
    register_state.cursor_x = 0;
    register_state.cursor_y = 0;
    register_state.color = 0x02u;
    register_state.control = 0x05u;
    video_memory_select_columns(TEXT_COLUMNS, text_attribute(register_state.color, false));
    register_state.vram_address = 0;
    register_state.vram_select_color = false;
    read_regs[REG_DATA_STATUS] = 0xFF00u | STATUS_READY;
    read_regs[REG_VRAM_ADDR_LOW] = 0xFF00u;
    read_regs[REG_VRAM_ADDR_HIGH] = 0xFF00u;
    read_regs[REG_VRAM_DATA] = 0xFF00u | ' ';
    read_regs[REG_CURSOR_X] = 0xFF00u;
    read_regs[REG_CURSOR_Y] = 0xFF00u;
    read_regs[REG_COLOR] = 0xFF00u | 0x02u;
    read_regs[REG_CONTROL] = 0xFF00u | 0x05u;
    select_sprite(0);
    registers_store_read(REG_SPR_MAX_ID, SPRITE_COUNT - 1u);
    text_palette_init();
    layers_init();
    storage_init();
    audio_init();
    registers_store_read(REG_API_ID, API_ID);
}

void registers_sync_vram(void)
{
    uint16_t address = register_state.vram_address;
    uint8_t high = (uint8_t)(((address >> 8) & (video_memory_columns() == TEXT80_COLUMNS ? 0x07u : 0x03u)) |
                             (register_state.vram_select_color ? 0x80u : 0x00u));
    uint8_t value = 0u;
    if (address < video_memory_size()) {
        value = register_state.vram_select_color ?
                video_memory_get_attribute(address) :
                video_memory_get_character(address);
    }
    registers_store_read(REG_VRAM_ADDR_LOW, address & 0xFFu);
    registers_store_read(REG_VRAM_ADDR_HIGH, high);
    if (!window_register) registers_store_read(REG_VRAM_DATA, value);
}

void registers_sync_cursor(void)
{
    registers_store_read(REG_CURSOR_X, register_state.cursor_x);
    registers_store_read(REG_CURSOR_Y, register_state.cursor_y);
}

void registers_set_status(uint32_t status)
{
    registers_store_read(REG_DATA_STATUS, status);
}

void registers_set_frame_status(uint16_t next_line)
{
    uint32_t status =
        STATUS_READY | (next_line >= VGA_HEIGHT ? STATUS_VBLANK : 0u);
    registers_set_status(status);
}

void registers_advance_vram_read(void)
{
    if (window_register) return;
    uint16_t address = register_state.vram_address + 1u;
    if (address >= video_memory_size()) {
        address = 0u;
    }
    register_state.vram_address = address;
    registers_sync_vram();
}

void registers_poll_vram_dma_increment(int dma_channel)
{
    if (dma_channel >= 0 && (dma_hw->intr & (1u << dma_channel))) {
        dma_hw->intr = (1u << dma_channel);
        if (dma_hw->ch[dma_channel].read_addr == (uintptr_t)&read_regs[REG_VRAM_DATA]) {
            registers_advance_vram_read();
        }
    }
}

volatile uint32_t *registers_read_table(void)
{
    return read_regs;
}

void registers_write(uint8_t register_id, uint8_t data)
{
    switch ((RegisterId)register_id) {
        case REG_DATA_STATUS:
            break;
        case REG_SPR_ID:
            select_sprite(data);
            break;
        case REG_SPR_X_LO:
        case REG_SPR_X_HI:
        case REG_SPR_Y:
            registers_store_read((RegisterId)register_id, data);
            break;
        case REG_SPR_VISIBLE:
            registers_store_read(REG_SPR_VISIBLE, data != 0);
            break;
        case REG_SPR_APPLY_STATUS:
            if (data == 1) {
                uint16_t x = (uint8_t)read_regs[REG_SPR_X_LO] |
                             ((uint8_t)read_regs[REG_SPR_X_HI] << 8);
                registers_store_read(REG_SPR_APPLY_STATUS,
                    sprites_move((uint8_t)read_regs[REG_SPR_ID], x,
                                 (uint8_t)read_regs[REG_SPR_Y],
                                 (uint8_t)read_regs[REG_SPR_VISIBLE] != 0));
            }
            break;
        case REG_SPR_MAX_ID:
            if (data<=11
#ifndef PICOVGA_RP2040
                || data == TEXT80_CAPABILITY_BANK
#endif
            ) {
                response_bank=data;
                registers_store_read(REG_SPR_MAX_ID,response());
            }
            break;
        case REG_API_ID:
#ifndef PICOVGA_RP2040
            if (data >= FENCE_FIRST && data <= FENCE_EXIT) {
                /* The echo acknowledges queued writes, not SD I/O completion. */
                registers_refresh_response();
                registers_store_read(REG_API_ID, data == FENCE_EXIT ? API_ID : data);
                break;
            }
#endif
            text_palette_select(data);
            break;
        case REG_VRAM_ADDR_LOW:
            window_register = 0;
            register_state.vram_address =
                (uint16_t)((register_state.vram_address & 0xFF00u) | data);
            registers_sync_vram();
            break;
        case REG_VRAM_ADDR_HIGH:
            window_register = 0;
            register_state.vram_select_color = (data & 0x80u) != 0u;
            register_state.vram_address =
                (uint16_t)((register_state.vram_address & 0x00FFu) |
                           ((uint16_t)(data & (video_memory_columns() == TEXT80_COLUMNS ? 0x07u : 0x03u)) << 8));
            registers_sync_vram();
            break;
        case REG_VRAM_DATA:
            if (register_state.vram_address < video_memory_size()) {
                if (register_state.vram_select_color) {
                    video_memory_set_attribute(register_state.vram_address, data);
                } else {
                    video_memory_set_character(register_state.vram_address, data);
                    uint8_t attribute = text_attribute(register_state.color, register_state.control & 2u);
                    video_memory_set_attribute(register_state.vram_address, attribute);
                }
            }
            if (++register_state.vram_address >= video_memory_size()) {
                register_state.vram_address = 0;
            }
            registers_sync_vram();
            break;
        case REG_CURSOR_X:
            if (data < video_memory_columns()) {
                register_state.cursor_x = data;
                registers_store_read(REG_CURSOR_X, register_state.cursor_x);
            }
            break;
        case REG_CURSOR_Y:
            if (data < TEXT_ROWS) {
                register_state.cursor_y = data;
                registers_store_read(REG_CURSOR_Y, register_state.cursor_y);
            }
            break;
        case REG_COLOR:
            register_state.color = data;
            registers_store_read(REG_COLOR, register_state.color);
            break;
        case REG_CONTROL:
            if (data == 0x80u) {
                video_memory_clear(text_attribute(register_state.color, false));
                register_state.cursor_x = 0;
                register_state.cursor_y = 0;
                registers_sync_cursor();
                registers_sync_vram();
            } else {
                registers_set_control(data);
                if (data & 0x80u) {
                    video_memory_clear(text_attribute(register_state.color, false));
                    register_state.cursor_x = 0;
                    register_state.cursor_y = 0;
                    registers_sync_cursor();
                }
                registers_sync_vram();
            }
            break;
    }
}

void registers_reset(void)
{
    window_register = 0;
    text_palette_reset();
    layers_reset();
    storage_reset();
    audio_reset();
    response_bank=0;
    registers_store_read(REG_SPR_MAX_ID,255);
    registers_store_read(REG_API_ID, API_ID);
    select_sprite(0);
    register_state.color = 0x02u;
    register_state.control = 0x05u;
    video_memory_select_columns(TEXT_COLUMNS, text_attribute(register_state.color, false));
    register_state.vram_address = 0;
    register_state.vram_select_color = false;
    video_memory_clear(text_attribute(register_state.color, false));
    register_state.cursor_x = 0;
    register_state.cursor_y = 0;
    registers_sync_cursor();
    registers_sync_vram();
    registers_store_read(REG_COLOR, register_state.color);
    registers_store_read(REG_CONTROL, register_state.control);
}

uint8_t registers_get_cursor_x(void) { return register_state.cursor_x; }
uint8_t registers_get_cursor_y(void) { return register_state.cursor_y; }
uint8_t registers_get_color(void) { return register_state.color; }
uint8_t registers_get_control(void) { return register_state.control; }
uint32_t registers_get_frame_count(void) { return register_state.frame_count; }
void registers_increment_frame_count(void) { register_state.frame_count++; }

void registers_set_cursor(uint8_t cursor_x, uint8_t cursor_y)
{
    if (cursor_x < video_memory_columns()) register_state.cursor_x = cursor_x;
    if (cursor_y < TEXT_ROWS) register_state.cursor_y = cursor_y;
    registers_sync_cursor();
}

void registers_set_cursor_x(uint8_t cursor_x)
{
    if (cursor_x < video_memory_columns()) {
        register_state.cursor_x = cursor_x;
        registers_sync_cursor();
    }
}

void registers_set_cursor_y(uint8_t cursor_y)
{
    if (cursor_y < TEXT_ROWS) {
        register_state.cursor_y = cursor_y;
        registers_sync_cursor();
    }
}

void registers_set_color(uint8_t color)
{
    register_state.color = color;
    registers_store_read(REG_COLOR, register_state.color);
}

void registers_set_control(uint8_t control)
{
#ifdef PICOVGA_RP2040
    control &= (uint8_t)~TEXT80_CONTROL;
#else
    uint8_t columns = (control & TEXT80_CONTROL) ? TEXT80_COLUMNS : TEXT_COLUMNS;
    if (columns != video_memory_columns()) {
        video_memory_select_columns(columns, text_attribute(register_state.color, false));
        register_state.cursor_x = 0;
        register_state.cursor_y = 0;
        register_state.vram_address = 0;
        register_state.vram_select_color = false;
        window_register = 0;
        registers_sync_cursor();
        registers_sync_vram();
    }
#endif
    register_state.control = control & 0x7Fu;
    registers_store_read(REG_CONTROL, register_state.control);
}

void registers_clear_screen(void)
{
    video_memory_clear(text_attribute(register_state.color, false));
    register_state.cursor_x = 0;
    register_state.cursor_y = 0;
    registers_sync_cursor();
    registers_sync_vram();
}

uint16_t registers_get_vram_address(void)
{
    return register_state.vram_address;
}
