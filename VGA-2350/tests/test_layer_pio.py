import pathlib
import unittest
from collections import deque


class LayerScanout(unittest.TestCase):
    def simulate_lines(self, stall, rp2040=False):
        path = "vga_rp2040.pio" if rp2040 else "vga.pio"
        program = "vga_rgb" if rp2040 else "vga_rgb_layers"
        source = (pathlib.Path(__file__).resolve().parents[1] / path).read_text()
        code, labels = [], {}
        for line in source.split(f".program {program}\n")[1].splitlines():
            line = line.partition(";")[0].strip()
            if line.endswith(":"):
                labels[line[:-1]] = len(code)
            elif line and not line.startswith("."):
                code.append(line.replace(",", "").split())

        fifo, expected = deque(), []
        period, visible = (800, 640) if rp2040 else (1600, 1280)
        pixel_bits, pixels_per_word = (3, 8) if rp2040 else (9, 3)
        pull_threshold = pixel_bits * pixels_per_word
        widths = (320, 320) if rp2040 else (320, 640, 640, 320)
        for row, width in enumerate(widths):
            fifo.append((width - 1) | ((row == 2) << 10) | ((width == 640) << 11))
            pixels = [(i + row * 31) & ((1 << pixel_bits) - 1) for i in range(width)]
            expected.append(pixels)
            for i in range(0, width, pixels_per_word):
                fifo.append(sum(p << (j * pixel_bits)
                                for j, p in enumerate(pixels[i:i + pixels_per_word])))

        pc = tick = x = y = osr = 0
        shifted = pull_threshold
        last_irq = 0 if rp2040 else -1
        rows, times, blank = [], [], []
        while fifo or shifted < pull_threshold or pc:
            self.assertLess(tick, 30000)
            op, *args = code[pc]
            pc = (pc + 1) % len(code)
            delay = int(args.pop()[1:-1]) if args[-1].startswith("[") else 0
            if op == "out":
                dest, n = args[0], int(args[1])
                if shifted >= pull_threshold:
                    osr, shifted = fifo.popleft(), 0
                value = osr & ((1 << n) - 1)
                osr >>= n
                shifted += n
                if dest == "x":
                    x = value
                elif dest == "y":
                    y = value
                elif dest == "pins":
                    rows[-1].append(value)
                    times[-1].append(tick)
                else:
                    self.assertEqual(dest, "null")
            elif op == "jmp":
                if len(args) == 1 or (args[0] == "!y" and not y) or (args[0] == "x--" and x):
                    pc = labels[args[-1]]
                if args[0] == "x--":
                    x -= 1
            elif op == "wait":
                if args[1] == "gpio":
                    self.assertEqual(args[2], "PIN_VGA_VSYNC")
                    # Independent sync generator: a two-line low pulse.
                    while int(not (3100 <= tick % 16000 < 6300)) != int(args[0]):
                        tick += 1
                else:
                    self.assertEqual(args, ["1", "irq", "0"])
                    tick = max(tick, (last_irq + 1) * period)
                    last_irq = tick // period
                    rows.append([])
                    times.append([])
            elif op == "irq":
                self.assertEqual(args, ["clear", "0"])
                last_irq = tick // period
            else:
                self.assertEqual((op, args), ("mov", ["pins", "null"]))
                blank.append(tick)
                if len(blank) == (1 if rp2040 else 2):
                    tick += stall
            tick += 1 + delay
        self.assertEqual(rows, expected)
        for width, ticks, off in zip(widths, times, blank):
            self.assertEqual(off - ticks[0], visible)
            self.assertEqual(ticks, list(range(ticks[0], off, visible // width)))
        return [row[0] for row in times]

    def test_header_changes_width_without_losing_next_line(self):
        self.assertEqual(self.simulate_lines(0)[2], 6401)

    def test_late_rgb_stream_restarts_at_physical_frame_boundary(self):
        self.assertEqual(self.simulate_lines(7400)[2], 22401)

    def test_rp2040_late_header_does_not_start_pixels_midline(self):
        self.assertEqual(self.simulate_lines(0, rp2040=True), [801, 1601])
        self.assertEqual(self.simulate_lines(240, rp2040=True), [801, 2401])


if __name__ == "__main__":
    unittest.main()
