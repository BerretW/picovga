# Hardware Profiles

The only supported hardware profile is `Waveshare RP2040-Zero`.

The board profile declares all GPIO pins, clock and voltage settings, PIO
state-machine assignments, control polarities, GPIO pull resistors, drive
strength, and status LED parameters. The source of each hardware setting is
[VGA-2040/boards/waveshare_rp2040_zero.h](../VGA-2040/boards/waveshare_rp2040_zero.h).

An experimental RP2350 port is in
[VGA-2350/](../VGA-2350/); its board profile is
[olimex_rp2350_xxl.h](../VGA-2350/boards/olimex_rp2350_xxl.h).
Basic 65C02 register writes and reads have been confirmed on the Olimex
prototype. Use [vga2350-rw.bas](../examples/vga2350-rw.bas) with the normal
firmware to check register and VRAM/CRAM readback. Bus timing margins and
reliability under sustained load have not been measured.

The current PIO programs require contiguous D0-D7, A0-A2, and RGB pins.
The board profile contains `_Static_assert` checks for these layouts and for
the relevant PIO state-machine and pin conflicts.
