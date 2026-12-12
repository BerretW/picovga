import re
import unittest
from pathlib import Path


def read_program():
    source = (Path(__file__).resolve().parents[1] / "bus.pio").read_text()
    body = source.split(".program acia_read\n", 1)[1].split(".wrap\n", 1)[0]
    instructions = []
    labels = {}
    for line in body.splitlines():
        line = line.split(";", 1)[0].strip()
        if not line or line.startswith("."):
            continue
        if line.endswith(":"):
            labels[line[:-1]] = len(instructions)
        else:
            instructions.append(re.split(r"[\s,]+", line))
    return instructions, labels


class ReadStateMachine:
    def __init__(self):
        self.instructions, self.labels = read_program()
        self.pc = 0
        self.mem_r = 1
        self.cs = 1
        self.address = 0
        self.base = 0x20001000
        self.isr = 0
        self.shift_count = 0
        self.osr = 0
        self.directions = 0
        self.pins = 0
        self.response = 0
        self.requests = []

    def run_until_wait(self):
        for _ in range(100):
            op = self.instructions[self.pc]
            next_pc = (self.pc + 1) % len(self.instructions)
            if op[0] == "wait":
                if self.mem_r != int(op[1]):
                    return
            elif op[0] == "jmp":
                if self.cs:
                    next_pc = self.labels[op[2]]
            elif op[0] == "in":
                count = int(op[2])
                value = {"x": self.base >> 4, "pins": self.address, "null": 0}[op[1]]
                self.isr = ((self.isr << count) | (value & ((1 << count) - 1))) & 0xFFFFFFFF
                self.shift_count += count
                if self.shift_count == 32:
                    self.requests.append(self.isr)
                    self.isr = self.shift_count = 0
            elif op[0] == "pull":
                self.osr = self.response
            elif op[0] == "out":
                value = self.osr & ((1 << int(op[2])) - 1)
                self.osr >>= int(op[2])
                if op[1] == "pins":
                    self.pins = value
                elif op[1] == "pindirs":
                    self.directions = value
                else:
                    self.fail_instruction(op)
            elif op == ["mov", "osr", "null"]:
                self.osr = 0
            else:
                self.fail_instruction(op)
            self.pc = next_pc
        raise AssertionError("PIO program did not reach a wait")

    @staticmethod
    def fail_instruction(op):
        raise AssertionError(f"Unsupported PIO instruction: {op}")


class ReadBusTest(unittest.TestCase):
    def test_selected_then_unselected_read_releases_bus(self):
        sm = ReadStateMachine()
        sm.cs = 0
        sm.mem_r = 0
        sm.address = 1
        sm.response = 0xA500FF10
        sm.run_until_wait()
        self.assertEqual(sm.requests, [sm.base + 4])
        self.assertEqual((sm.pins, sm.directions), (0x10, 0xFF))

        sm.mem_r = 1
        sm.run_until_wait()
        self.assertEqual(sm.directions, 0)
        sm.cs = 1
        sm.mem_r = 0
        sm.run_until_wait()
        self.assertEqual(sm.directions, 0)
        sm.mem_r = 1
        sm.run_until_wait()
        self.assertEqual(sm.directions, 0)
        self.assertEqual(sm.requests, [sm.base + 4])

    def test_all_register_addresses(self):
        for reg in range(4):
            with self.subTest(reg=reg):
                sm = ReadStateMachine()
                sm.cs = 0
                sm.mem_r = 0
                sm.address = reg
                sm.response = (reg << 24) | 0xFF00 | (0x40 + reg)
                sm.run_until_wait()
                self.assertEqual(sm.requests, [sm.base + 4 * reg])
                self.assertEqual((sm.pins, sm.directions), (0x40 + reg, 0xFF))


if __name__ == "__main__":
    unittest.main()
