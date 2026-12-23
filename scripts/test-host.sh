#!/usr/bin/env bash
# Native tests; run from the repository root. No Pico SDK required.
set -euo pipefail
export UBSAN_OPTIONS=halt_on_error=1
mkdir -p build-host
run_test() {
  local name="$1"
  shift
  gcc -std=c11 -Wall -Wextra -Werror -O2 -g \
    -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie \
    "$@" -o "build-host/$name"
  "build-host/$name"
  echo "PASS: $name"
}
run_test graphics-rp2040 VGA-2040/tests/graphics_test.c \
  VGA-2040/core/sprites.c VGA-2040/core/video_memory.c VGA-2040/graphics/renderer.c
run_test graphics-olimex VGA-2350/tests/graphics_test.c \
  VGA-2350/core/sprites.c VGA-2350/core/video_memory.c \
  VGA-2350/graphics/renderer.c VGA-2350/graphics/vga_pixels.c
run_test graphics-pga2350 -DPICOVGA_PGA2350 VGA-2350/tests/graphics_test.c \
  VGA-2350/core/sprites.c VGA-2350/core/video_memory.c \
  VGA-2350/core/text_palette.c VGA-2350/core/layers.c \
  VGA-2350/graphics/renderer.c VGA-2350/graphics/vga_pixels.c
run_test ports-olimex VGA-2350/tests/port_test.c VGA-2350/graphics/vga_pixels.c
run_test ports-pga2350 -DPICOVGA_PGA2350 VGA-2350/tests/port_test.c VGA-2350/graphics/vga_pixels.c
run_test ports-ignore-reset -DPICOVGA_IGNORE_BUS_RESET VGA-2350/tests/port_test.c VGA-2350/graphics/vga_pixels.c
run_test synth VGA-2350/tests/synth_test.c VGA-2350/core/synth.c
run_test sd-spi VGA-2350/tests/sd_spi_test.c
run_test busmon busmon/tests/bus_pins_test.c
python3 -B -m unittest discover -s VGA-2350/tests -p 'test_*.py' -v
