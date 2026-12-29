# Hardware Profiles

Firmware profiles exist for `Waveshare RP2040-Zero`, `Olimex PICO2-XXL`
and `Pimoroni PGA2350`. Hardware validation and available features differ
by profile. The assembled Pimoroni PGA2350 carrier is the current primary
development platform.

The board profile declares all GPIO pins, clock and voltage settings, PIO
state-machine assignments, control polarities, GPIO pull resistors, drive
strength, and status LED parameters. All three boards are built from the
same [VGA-2350](../VGA-2350/) source tree and expose the same command set and
API ID `$A6`; the profiles live in [VGA-2350/boards/](../VGA-2350/boards/).

| | RP2040-Zero | Olimex V2 | PGA2350 |
|---|---|---|---|
| Registers on the bus | 8 (8-15 through `ESC $0D`/`$0E`) | 16 | 16 |
| DAC | RGB111 | RGB333 | RGB333 |
| Sprite IDs, layers | 0-255, six | 0-255, six | 0-255, six |
| Bitmap modes | 320x240 | 320x240, 640x480 | 320x240, 640x480 |
| Audio, SD | unsupported status | yes | yes |

The unified build has not yet been validated on any of the boards.

## Waveshare RP2040-Zero

[Board header](../VGA-2350/boards/waveshare_rp2040_zero.h). GP0-GP7 data,
GP8-GP10 A0-A2, GP11-GP13 `/MEM_R`, `/CS`, `/MEM_W`, GP14/15 sync, GP16 LED,
GP26-GP28 RGB, GP29 `/RESET`. It uses the RP2040-specific bus and VGA PIO
programs, which require contiguous D0-D7, A0-A2 and RGB pins (checked by
`_Static_assert`).

## Olimex PICO2-XXL V2

The experimental [Olimex V2 profile](../VGA-2350/boards/olimex_rp2350_xxl.h)
targets the [V2 carrier](../PCB/P65_Board/Olimex-2350-XXL/README.md), not the
earlier prototype. Run `build.bat olimex-v2` (or choose `4` / `P`).
The firmware uses GP16–GP23 as data inputs, GP0–GP7 as dedicated outputs,
and GP43 for bus reset. GP47 (`BUS_READY`) stays low during setup and
while firmware handles reset; the carrier gates the P65 read driver with
`BUS_READY`, `/RESET`, `/DEV_2` and `/MEM_R`.

| GPIO | Carrier signal |
|---|---|
| 0-7 / 16-23 | Data out / data in |
| 26-31 | A0-A5; A0-A3 select one of 16 registers |
| 12, 13, 14, 15 | `/MEM_R`, `/CS`, `/MEM_W`, PHI2 |
| 43, 47 | `/RESET`, BUS_READY |
| 32-34, 35-37, 38-40 | R, G, B |
| 41, 42 | HSYNC, VSYNC |
| 44, 46 | Left and right PWM audio |
| 9, 10, 11, 24 | microSD on the module: CS, SCK, MOSI, MISO (SPI1) |

Earlier Olimex hardware results do not validate V2. Start with a slow
65C02 clock, run the [write test](../examples/bus-test.bas) and then the
[read/write test](../examples/vga2350-rw.bas).

## Pimoroni PGA2350

Select `5` / `G` in `build.bat`, or configure `VGA-2350` with
`-DPICO_BOARD=pimoroni_pga2350` in a separate build directory. This
profile targets the [PGA2350 carrier](../PCB/P65_Board/PGA2350/README.md).
See the [carrier schematic](../PCB/P65_Board/PGA2350/carrier-schematic.png)
and [module schematic](../PCB/P65_Board/PGA2350/module-schematic.pdf).

| GPIO | Carrier signal |
|---|---|
| 0-7 | D0-D7, driven only for selected reads |
| 8-13 | A0-A5; only A0-A3 select one of 16 registers within DEV_2 |
| 14, 15, 16, 17 | `/MEM_R`, `/CS` (DEV_2), `/RESET`, PHI2 |
| 18 | IRQ transistor, not driven |
| 19-21, 22-24, 25-27 | R1-R3, G1-G3, B1-B3 |
| 28, 29 | HSYNC, VSYNC |
| 30, 31 | Left and right PWM audio; A5 game synthesizer |
| 32 | SPI0 RX: card MISO / DO |
| 33 | SD chip select (active low, driven by firmware) |
| 34, 35 | SPI0 SCK and TX (card MOSI / DI) |
| 47 | On-module PSRAM CS, reserved |

There is no firmware status LED. The VGA timing uses the same unqualified
252 MHz overclock as the Olimex port. For bring-up, check the boot banner
and sync first (31.5 kHz horizontal, 60 Hz vertical). Standalone VGA and
stereo audio have been observed on this carrier; the standalone AV test does
not exercise the bus. The user also confirmed working sound and creation of
`/PGADEMO.TXT` by the BASIC SD test with the development A5 bus firmware.
The user subsequently declared the tested A5 firmware stable. This does not
establish long-term reliability or performance under every load.

The A5 profile expects 3.3 V SD logic and a common ground. No
card-detect or write-protect contact is assumed. The card is optional: boot,
graphics and the synthesizer do not depend on successful card initialization.

For 65C02 bring-up, load the normal `pet_vga.uf2`, not `pga2350_av_test.uf2`.
Check for the `PICOVGA 40X25` banner; this build also shows
`PGA2350 / A7-1024Tiles` while retaining API ID `$A6` (the stable A5 has an
older banner). Set `BA` on line 15 of both BASIC
examples to the base address selected by the host's DEV_2 decoder (`49392`
is only the example default). Start with the [write test](../examples/bus-test.bas);
it clears the screen and writes a strip of 16 characters and attributes.
Only after this is visible run the [read/write test](../examples/vga2350-rw.bas).
It should print `PASS: COLOR, VRAM, CRAM` on the host. Neither a boot banner
nor a successful bus simulation verifies the physical bus timing.
