import pathlib
import unittest
from collections import deque


class LayerScanout(unittest.TestCase):
    def simulate_lines(self, stall):
        source = (pathlib.Path(__file__).resolve().parents[1] / "vga.pio").read_text()
        code, labels = [], {}
        for line in source.split(".program vga_rgb_layers\n")[1].splitlines():
            line = line.partition(";")[0].strip()
            if line.endswith(":"):
                labels[line[:-1]] = len(code)
            elif line and not line.startswith("."):
                code.append(line.replace(",", "").split())

        fifo, expected = deque(), []
        widths = (320, 640, 640, 320)
        for row, width in enumerate(widths):
            fifo.append((width - 1) | ((row == 2) << 10) | ((width == 640) << 11))
            pixels = [(i + row * 31) & 511 for i in range(width)]
            expected.append(pixels)
            for i in range(0, width, 3):
                fifo.append(sum(p << (j * 9) for j, p in enumerate(pixels[i:i + 3])))

        pc = tick = x = y = osr = 0
        shifted = 27
        last_irq = -1
        rows, times, blank = [], [], []
        while fifo or shifted < 27 or pc:
            self.assertLess(tick, 30000)
            op, *args = code[pc]
            pc = (pc + 1) % len(code)
            delay = int(args.pop()[1:-1]) if args[-1].startswith("[") else 0
            if op == "out":
                dest, n = args[0], int(args[1])
                if shifted >= 27:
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
                    tick = max(tick, (last_irq + 1) * 1600)
                    last_irq = tick // 1600
                    rows.append([])
                    times.append([])
            elif op == "irq":
                self.assertEqual(args, ["clear", "0"])
                last_irq = tick // 1600
            else:
                self.assertEqual((op, args), ("mov", ["pins", "null"]))
                blank.append(tick)
                if len(blank) == 2:
                    tick += stall
            tick += 1 + delay
        self.assertEqual(rows, expected)
        for width, ticks, off in zip(widths, times, blank):
            self.assertEqual(off - ticks[0], 1280)
            self.assertEqual(ticks, list(range(ticks[0], off, 1280 // width)))
        return times[2][0]

    def test_header_changes_width_without_losing_next_line(self):
        self.assertEqual(self.simulate_lines(0), 6401)

    def test_late_rgb_stream_restarts_at_physical_frame_boundary(self):
        self.assertEqual(self.simulate_lines(7400), 22401)


if __name__ == "__main__":
    unittest.main()
