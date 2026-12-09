# PicoVGA Architecture

PicoVGA keeps hardware ownership separate from graphics logic:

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
