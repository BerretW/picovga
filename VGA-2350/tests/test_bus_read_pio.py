import pathlib
import re
import unittest
from functools import lru_cache, partial


@lru_cache
def load_program(name, board):
    root = pathlib.Path(__file__).resolve().parents[1]
    source = (root / "bus_65c02.pio").read_text()
    profile = (root / "boards" / f"{board}.h").read_text()
    for key, value in re.findall(r"^#define (\w+) (\d+)$", profile, re.M):
        source = re.sub(rf"\b{key}\b", value, source)
    source = re.sub(r"\(\((\d+) - (\d+) - (\d+)\) & 31\)",
                    lambda m: str((int(m[1]) - int(m[2]) - int(m[3])) & 31), source)
    program = source.split(f".program {name}\n", 1)[1].split(".program ", 1)[0]
    instructions = []
    labels = {}
    for line in program.splitlines():
        line = line.split(";", 1)[0].strip()
        if not line or line.startswith("."):
            continue
        if line.endswith(":"):
            labels[line[:-1]] = len(instructions)
        else:
            instructions.append(line.replace(",", "").split())
    return instructions, labels


class ReadMachine:
    def __init__(self, latency, program="bus_read", board="olimex_rp2350_xxl"):
        self.count = 16 if board == "pimoroni_pga2350" else 8
        if self.count == 16 and program == "bus_read":
            program = "bus_read16"
        self.instructions, self.labels = load_program(program, board)
        self.pc = self.labels["read_cycle"] if program == "bus_read16" else 0
        self.x = 0x20000100 // (self.count * 4)
        self.y = self.isr = self.osr = self.shift_count = 0
        self.phi2 = self.mem_r = self.cs = 0
        self.address = 0
        self.data = 0
        self.directions = 0
        self.output = 0
        self.fifo = []
        self.pending = []
        self.requests = []
        self.driven = []
        self.irqs = set()
        self.cache = [(0xFF00 | i) | ((0xFF00 | (i + 1)) << 16)
                      for i in range(0, 8, 2)]
        if self.count == 16:
            self.cache = [int.from_bytes(bytes(range(i, i+4)), "big") for i in range(0, 16, 4)]
        self.latency = latency
        self.tick = 0
        self.delay = 0
        self.mem_pin, self.data_pin, self.addr_pin = (
            (14, 0, 8) if board == "pimoroni_pga2350" else (12, 16, 26))
        self.in_base = self.addr_pin if program == "bus_read_dma_diagnostic" else self.mem_pin
        self.jump_on_mem_r = program != "bus_read_diagnostic"
        if program == "bus_read_diagnostic":
            self.x = 0xFF05

    def run(self, ticks, phi2, mem_r=None, cs=0, address=0, data=0):
        if mem_r is None:
            mem_r = 0 if phi2 else 1
        self.phi2, self.mem_r, self.cs, self.address = phi2, mem_r, cs, address
        self.data = data
        for _ in range(ticks):
            self.step()

    def step(self):
        self.tick += 1
        while self.pending and self.pending[0][0] <= self.tick:
            self.fifo.append(self.pending.pop(0)[1])

        if self.delay:
            self.delay -= 1
            return

        ins = self.instructions[self.pc]
        op = ins[0]
        next_pc = (self.pc + 1) % len(self.instructions)
        controls = self.mem_r | (self.cs << 1) | 4 | (self.phi2 << 3)
        pins = (controls << self.mem_pin) | (self.data << self.data_pin) | (self.address << self.addr_pin)
        input_pins = ((pins >> self.in_base) |
                      (pins << (32 - self.in_base))) & 0xFFFFFFFF

        if op == "nop":
            self.delay = int(ins[1].strip("[]")) if len(ins) > 1 else 0
        elif op == "wait":
            pin_value = (pins >> int(ins[3])) & 1
            if pin_value != int(ins[1]):
                return
        elif op == "jmp":
            if len(ins) == 2:
                next_pc = self.labels[ins[1]]
            elif ins[1] == "y--":
                previous = self.y
                self.y = (self.y - 1) & 0xFFFFFFFF
                if previous:
                    next_pc = self.labels[ins[2]]
            elif (ins[1] == "x!=y" and self.x != self.y) or (ins[1] == "!x" and not self.x) or (ins[1] == "!y" and not self.y) or (
                ins[1] == "pin" and (self.mem_r if self.jump_on_mem_r else self.phi2)
            ):
                next_pc = self.labels[ins[2]]
        elif op == "mov":
            if ins[2] == "rxfifo[y]":
                value = self.cache[self.y & 3]
            else:
                value = {"isr": self.isr, "osr": self.osr, "x": self.x, "null": 0, "~null": 0xffffffff,
                         "pins": input_pins,
                         "status": 0 if self.fifo else 0xFFFFFFFF}[ins[2]]
            if ins[1] == "pc":
                next_pc = value
            else:
                setattr(self, ins[1], value)
            if ins[1] == "isr":
                self.shift_count = 0
        elif op == "in":
            count = int(ins[2])
            value = {"pins": input_pins, "x": self.x, "y": self.y, "null": 0}[ins[1]]
            self.isr = ((self.isr << count) | (value & ((1 << count) - 1))) & 0xFFFFFFFF
            self.shift_count += count
            if self.shift_count == 32:
                self.requests.append(self.isr)
                self.pending.append((self.tick + self.latency, 0xFF00 | (self.isr >> 2 & (self.count - 1))))
                self.isr = self.shift_count = 0
        elif op == "out":
            count = int(ins[2])
            value = self.osr & ((1 << count) - 1)
            self.osr >>= count
            if ins[1] == "pins":
                self.output = value
            elif ins[1] in ("x", "y"):
                setattr(self, ins[1], value)
            elif ins[1] == "pindirs":
                self.directions = value
                if value:
                    self.driven.append((self.phi2, self.mem_r, self.cs, self.output))
        elif op == "set":
            setattr(self, ins[1], int(ins[2]))
        elif op == "pull":
            if not self.fifo:
                return
            self.osr = self.fifo.pop(0)
        elif op == "irq":
            self.irqs.add(int(ins[1]))
        else:
            raise AssertionError(f"Unknown instruction: {ins}")
        self.pc = next_pc


class BusReadTest(unittest.TestCase):
    machine = ReadMachine

    def test_dma_diagnostic_marks_output_and_requests_register(self):
        machine = self.machine(latency=5, program="bus_read_dma_diagnostic")
        machine.run(5, 0, address=6)
        machine.run(31, 1, address=6)
        machine.run(10, 0, address=6)
        self.assertEqual(machine.irqs, {0})
        self.assertEqual(machine.requests, [0x20000118])
        self.assertEqual(machine.directions, 0)

    def test_dma_diagnostic_does_not_mark_late_response_as_output(self):
        machine = self.machine(latency=60, program="bus_read_dma_diagnostic")
        machine.run(5, 0, address=6)
        machine.run(31, 1, address=6)
        machine.run(100, 0, address=6)
        self.assertEqual(machine.irqs, set())
        self.assertEqual(machine.requests, [0x20000118])
        self.assertEqual(machine.directions, 0)

    def test_diagnostic_fixed_value_and_unselected_cycles(self):
        for mem_r, cs in ((0, 0), (1, 0), (0, 1), (1, 1)):
            machine = self.machine(latency=0, program="bus_read_diagnostic")
            machine.run(5, 0)
            for high_tick in range(1, 32):
                machine.run(1, 1, mem_r=mem_r, cs=cs, address=6)
                if machine.directions:
                    break
            if mem_r == cs == 0:
                self.assertLessEqual(high_tick, 18)
                self.assertEqual(machine.driven, [(1, 0, 0, 5)])
            else:
                self.assertEqual(machine.driven, [])
            machine.run(10, 0, cs=cs)
            self.assertEqual(machine.directions, 0)
            self.assertEqual(machine.irqs, {0, 1} if mem_r == cs == 0 else set())

    def test_diagnostic_waits_for_controls_to_settle(self):
        machine = self.machine(latency=0, program="bus_read_diagnostic")
        machine.run(5, 0)
        machine.run(3, 1, mem_r=1, cs=1)
        machine.run(28, 1, mem_r=0, cs=0, address=6)
        machine.run(10, 0)
        self.assertEqual(machine.driven, [(1, 0, 0, 5)])
        self.assertEqual(machine.irqs, {0, 1})
        self.assertEqual(machine.directions, 0)

    def test_diagnostic_rejects_late_write(self):
        machine = self.machine(latency=0, program="bus_read_diagnostic")
        machine.run(5, 0)
        machine.run(3, 1, mem_r=0, cs=0)
        machine.run(28, 1, mem_r=1, cs=0, address=6)
        machine.run(10, 0)
        self.assertEqual(machine.driven, [])
        self.assertEqual(machine.irqs, set())

    def test_selected_reads_all_registers(self):
        for address in range(self.machine(latency=0).count):
            machine = self.machine(latency=5)
            machine.run(5, 0)
            machine.run(100, 1, address=address)
            machine.run(10, 0, address=address)
            self.assertEqual(machine.requests, [])
            self.assertEqual(machine.driven, [(1, 0, 0, address)])
            self.assertEqual(machine.directions, 0)
            self.assertEqual(machine.irqs, {0} if address == 3 else set())

    def test_write_and_unselected_read_do_not_drive(self):
        for mem_r, cs in ((1, 0), (0, 1), (1, 1)):
            machine = self.machine(latency=5)
            machine.run(5, 0)
            machine.run(100, 1, mem_r=mem_r, cs=cs)
            machine.run(10, 0, mem_r=mem_r, cs=cs)
            self.assertEqual(machine.requests, [])
            self.assertEqual(machine.driven, [])

    def test_selected_read_ignores_data_and_higher_address_bits(self):
        machine = self.machine(latency=5)
        machine.run(5, 0)
        machine.run(31, 1, address=0x3e, data=0xff)
        machine.run(10, 0, address=0x3e, data=0xff)
        self.assertEqual(machine.requests, [])
        self.assertEqual(machine.driven, [(1, 0, 0, 0x3e % machine.count)])
        self.assertEqual(machine.directions, 0)

    def test_read_drives_within_4mhz_high_phase_in_model(self):
        machine = self.machine(latency=5)
        machine.run(5, 0)
        for high_tick in range(1, 32):
            machine.run(1, 1, address=6)
            if machine.directions:
                break
        else:
            self.fail("DMA response missed the modeled PHI2 high phase")
        self.assertLessEqual(high_tick, 16)
        self.assertEqual(machine.driven, [(1, 0, 0, 6)])

    def test_selected_read_after_controls_settle(self):
        machine = self.machine(latency=5)
        machine.run(5, 0, address=6)
        machine.run(6, 1, mem_r=1, cs=1, address=6)
        machine.run(25, 1, mem_r=0, cs=0, address=6)
        machine.run(10, 0, address=6)
        self.assertEqual(machine.requests, [])
        self.assertEqual(machine.driven, [(1, 0, 0, 6)])
        self.assertEqual(machine.directions, 0)

    def test_read_pulse_ends_before_selection(self):
        machine = self.machine(latency=5)
        machine.run(5, 0, address=3)
        machine.run(1, 1, address=3)
        machine.run(30, 0, address=3)
        self.assertEqual(machine.requests, [])
        self.assertEqual(machine.driven, [])

    def test_select_settles_after_read_strobe(self):
        for address in (6, 7):
            machine = self.machine(latency=0)
            machine.run(31, 0, cs=1)
            machine.run(7, 1, cs=1, address=0)
            machine.run(24, 1, cs=0, address=address)
            self.assertEqual(machine.driven, [(1, 0, 0, address)])
            self.assertEqual(machine.directions, 0xff)
            machine.run(10, 0)
            self.assertEqual(machine.directions, 0)

    def test_consecutive_reads_while_chip_select_stays_active(self):
        machine = self.machine(latency=5)
        machine.run(31, 0, address=2)
        machine.run(31, 1, address=2)
        machine.run(31, 0, address=6)
        machine.run(31, 1, address=6)
        machine.run(10, 0, address=6)
        self.assertEqual(machine.requests, [])
        self.assertEqual(machine.driven, [(1, 0, 0, 2), (1, 0, 0, 6)])
        self.assertEqual(machine.directions, 0)

    def test_packed_registers_are_independent(self):
        machine = self.machine(latency=0)
        if machine.count == 16:
            machine.cache[1] = 0x040505A6
        else:
            machine.cache[3] = 0xFFA6FF05
        machine.run(31, 0, address=6)
        machine.run(31, 1, address=6)
        machine.run(31, 0, address=7)
        machine.run(31, 1, address=7)
        machine.run(31, 0, address=6)
        if machine.count == 16:
            machine.cache[1] = 0x040512A6
        else:
            machine.cache[3] = 0xFFA6FF12
        machine.run(31, 1, address=6)
        machine.run(10, 0, address=6)
        self.assertEqual(machine.driven,
                         [(1, 0, 0, 5), (1, 0, 0, 0xA6), (1, 0, 0, 0x12)])
        self.assertEqual(machine.directions, 0)

    def test_unselected_cycle_then_selected_read(self):
        machine = self.machine(latency=5)
        machine.run(5, 0)
        machine.run(31, 1, mem_r=1, address=7, data=0xff)
        machine.run(31, 0, mem_r=1, address=7)
        machine.run(31, 1, address=2)
        machine.run(10, 0, address=2)
        self.assertEqual(machine.requests, [])
        self.assertEqual(machine.driven, [(1, 0, 0, 2)])

    def test_late_dma_response_is_discarded(self):
        machine = self.machine(latency=60, program="bus_read_dma_diagnostic")
        machine.run(5, 0)
        machine.run(25, 1, address=3)
        machine.run(100, 0, address=3)
        self.assertEqual(machine.driven, [])
        machine.run(100, 1, address=6)
        machine.run(10, 0, address=6)
        self.assertEqual(machine.requests, [0x2000010C, 0x20000118])
        self.assertEqual(machine.driven, [(1, 0, 0, 6)])
        self.assertEqual(machine.directions, 0)

    def test_phi2_falls_before_output_enable(self):
        machine = self.machine(latency=5)
        machine.run(5, 0)
        for _ in range(100):
            if machine.pc == machine.labels["read_output"]:
                break
            machine.run(1, 1, address=2)
        else:
            self.fail("DMA response was not received")
        machine.run(1, 1, address=2)
        machine.run(10, 0, mem_r=1, address=2)
        self.assertEqual(machine.driven, [])
        self.assertEqual(machine.directions, 0)


class PgaBusReadTest(BusReadTest):
    machine = staticmethod(partial(ReadMachine, board="pimoroni_pga2350"))

    def test_four_bit_dma_address(self):
        machine = self.machine(latency=5, program="bus_read_dma_diagnostic")
        machine.run(5, 0, address=15)
        machine.run(31, 1, address=15)
        machine.run(10, 0, address=15)
        self.assertEqual(machine.requests, [0x2000013c])
        self.assertEqual(machine.driven, [(1, 0, 0, 15)])

    def test_every_port_meets_read_window(self):
        for address in range(16):
            machine = self.machine(latency=0)
            machine.run(31, 0, address=address)
            machine.run(16, 1, address=address)
            self.assertEqual(machine.driven, [(1, 0, 0, address)])
            machine.run(15, 1, address=address)
            machine.run(10, 0)
            self.assertEqual(machine.directions, 0)


if __name__ == "__main__":
    unittest.main()
