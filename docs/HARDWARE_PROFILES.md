# Hardware Profiles

Firmware profiles exist for `Waveshare RP2040-Zero`, `Olimex PICO2-XXL`
and `Pimoroni PGA2350`. Hardware validation and available features differ
by profile. The assembled Pimoroni PGA2350 carrier is the current primary
development platform.

The board profile declares all GPIO pins, clock and voltage settings, PIO
state-machine assignments, control polarities, GPIO pull resistors, drive
strength, and status LED parameters. The RP2040-Zero settings are in
[VGA-2040/boards/waveshare_rp2040_zero.h](../VGA-2040/boards/waveshare_rp2040_zero.h).

The experimental Olimex profile is in [VGA-2350/](../VGA-2350/); its board
header is
[olimex_rp2350_xxl.h](../VGA-2350/boards/olimex_rp2350_xxl.h).
Basic 65C02 register writes and reads have been confirmed on the Olimex
prototype with the earlier bus wiring. The current profile does not match
the [Olimex V2 carrier](../PCB/P65_Board/Olimex-2350-XXL/README.md).
On the earlier prototype, use [vga2350-rw.bas](../examples/vga2350-rw.bas)
with the normal firmware to check register and VRAM/CRAM readback. Bus
timing margins and reliability under sustained load have not been measured.

The current PIO programs require contiguous D0-D7, A0-A2, and RGB pins.
The board profile contains `_Static_assert` checks for these layouts and for
the relevant PIO state-machine and pin conflicts.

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
Check for the `PICOVGA 40X25` banner; A6 additionally shows `PGA2350 / A6-DEV.`
(the stable A5 has an older banner). Set `BA` on line 15 of both BASIC
examples to the base address selected by the host's DEV_2 decoder (`49392`
is only the example default). Start with the [write test](../examples/bus-test.bas);
it clears the screen and writes a strip of 16 characters and attributes.
Only after this is visible run the [read/write test](../examples/vga2350-rw.bas).
It should print `PASS: COLOR, VRAM, CRAM` on the host. Neither a boot banner
nor a successful bus simulation verifies the physical bus timing.
