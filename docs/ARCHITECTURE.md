# PicoVGA Architecture

PicoVGA keeps hardware ownership separate from graphics logic. One source tree
([VGA-2350](../VGA-2350/)) is built for RP2040 and RP2350; chip differences are
confined to `hardware/` (`*_rp2040.c` on RP2040), the bitmap storage in
`core/layers.c`, the pixel format in `graphics/vga_pixels.h` and
`core/no_devices.c` (audio and SD stubs on RP2040).

```text
65C02
  -> Bus PIO / DMA
  -> Registers
  -> Terminal / Video Memory / Sprites
  -> Renderer
  -> VGA PIO / DMA
  -> Monitor
```

Core 0 initializes the board, receives bus writes, updates register state,
and polls the DMA read completion. Core 1 generates VGA scanlines and DMA
transfers. Shared terminal, video memory, sprite, and register state is
designed for the original single-core ownership and is not protected by
new synchronization primitives.
