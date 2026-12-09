# Hardware Profiles

The only supported hardware profile is `Waveshare RP2040-Zero`.

The board profile declares all GPIO pins, clock and voltage settings, PIO
state-machine assignments, control polarities, GPIO pull resistors, drive
strength, and status LED parameters. The source of each hardware setting is
[VGA/boards/waveshare_rp2040_zero.h](../VGA/boards/waveshare_rp2040_zero.h).

The current PIO programs require contiguous D0-D7, A0-A2, and RGB pins.
The board profile contains `_Static_assert` checks for these layouts and for
the relevant PIO state-machine and pin conflicts.
