# Tests

Available automated validation is blocked because the command runner could
not execute CMake. Run the VS Code task `Build VGA (Ninja)` after the shell
environment is restored, then inspect the UF2 output and complete the hardware
checklist below.

Hardware regression checklist:

- Stable VGA output and colors
- Boot screen and text printing
- Cursor, scroll, and clear
- Direct VRAM and CRAM writes
- Register reads and auto-increment
- Sprite rendering and movement
- Reset behavior
- Existing BASIC stress test
- 65C02 at 4 MHz
