import pathlib
import unittest


def load_program():
    source = (pathlib.Path(__file__).resolve().parents[1] / "bus_65c02.pio").read_text()
    program = source.split(".program bus_read", 1)[1]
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
    def __init__(self, latency):
        self.instructions, self.labels = load_program()
        self.pc = 0
        self.x = 0x20000100 >> 5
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
        self.latency = latency
        self.tick = 0

    def run(self, ticks, phi2, mem_r=0, cs=0, address=0, data=0):
        self.phi2, self.mem_r, self.cs, self.address = phi2, mem_r, cs, address
        self.data = data
        for _ in range(ticks):
            self.step()

    def step(self):
        self.tick += 1
        while self.pending and self.pending[0][0] <= self.tick:
            self.fifo.append(self.pending.pop(0)[1])

        ins = self.instructions[self.pc]
        op = ins[0]
        next_pc = (self.pc + 1) % len(self.instructions)
        pins = (self.mem_r << 12) | (self.cs << 13) | (1 << 14)
        pins |= (self.phi2 << 15) | (self.data << 16) | (self.address << 26)

        if op == "wait":
            if self.phi2 != int(ins[1]):
                return
        elif op == "jmp":
            if len(ins) == 2:
                next_pc = self.labels[ins[1]]
            elif (ins[1] == "!y" and not self.y) or (ins[1] == "pin" and self.phi2):
                next_pc = self.labels[ins[2]]
        elif op == "mov":
            value = {"isr": self.isr, "osr": self.osr, "null": 0,
                     "status": 0 if self.fifo else 0xFFFFFFFF}[ins[2]]
            setattr(self, ins[1], value)
            if ins[1] == "isr":
                self.shift_count = 0
        elif op == "in":
            count = int(ins[2])
            value = {"pins": pins >> 12, "x": self.x, "y": self.y, "null": 0}[ins[1]]
            self.isr = ((self.isr << count) | (value & ((1 << count) - 1))) & 0xFFFFFFFF
            self.shift_count += count
            if self.shift_count == 32:
                self.requests.append(self.isr)
                self.pending.append((self.tick + self.latency, 0xFF00 | (self.isr >> 2 & 7)))
                self.isr = self.shift_count = 0
        elif op == "out":
            count = int(ins[2])
            value = self.osr & ((1 << count) - 1)
            self.osr >>= count
            if ins[1] == "pins":
                self.output = value
            elif ins[1] == "y":
                self.y = value
            elif ins[1] == "pindirs":
                self.directions = value
                if value:
                    self.driven.append((self.phi2, self.mem_r, self.cs, self.output))
        elif op == "pull":
            if not self.fifo:
                return
            self.osr = self.fifo.pop(0)
        else:
            raise AssertionError(f"Unknown instruction: {ins}")
        self.pc = next_pc


class BusReadTest(unittest.TestCase):
    def test_selected_reads_all_registers(self):
        for address in range(8):
            machine = ReadMachine(latency=5)
            machine.run(5, 0)
            machine.run(100, 1, address=address)
            machine.run(10, 0, address=address)
            self.assertEqual(machine.requests, [0x20000100 + 4 * address])
            self.assertEqual(machine.driven, [(1, 0, 0, address)])
            self.assertEqual(machine.directions, 0)

    def test_write_and_unselected_read_do_not_drive(self):
        for mem_r, cs in ((1, 0), (0, 1), (1, 1)):
            machine = ReadMachine(latency=5)
            machine.run(5, 0)
            machine.run(100, 1, mem_r=mem_r, cs=cs)
            machine.run(10, 0, mem_r=mem_r, cs=cs)
            self.assertEqual(machine.requests, [])
            self.assertEqual(machine.driven, [])

    def test_selected_read_ignores_data_and_higher_address_bits(self):
        machine = ReadMachine(latency=5)
        machine.run(5, 0)
        machine.run(31, 1, address=0x3e, data=0xff)
        machine.run(10, 0, address=0x3e, data=0xff)
        self.assertEqual(machine.requests, [0x20000118])
        self.assertEqual(machine.driven, [(1, 0, 0, 6)])
        self.assertEqual(machine.directions, 0)

    def test_read_drives_within_4mhz_high_phase_in_model(self):
        machine = ReadMachine(latency=5)
        machine.run(5, 0)
        for high_tick in range(1, 32):
            machine.run(1, 1, address=6)
            if machine.directions:
                break
        else:
            self.fail("DMA response missed the modeled PHI2 high phase")
        self.assertLessEqual(high_tick, 23)
        self.assertEqual(machine.driven, [(1, 0, 0, 6)])

    def test_unselected_cycle_then_selected_read(self):
        machine = ReadMachine(latency=5)
        machine.run(5, 0)
        machine.run(31, 1, mem_r=1, address=7, data=0xff)
        machine.run(31, 0, mem_r=1, address=7)
        machine.run(31, 1, address=2)
        machine.run(10, 0, address=2)
        self.assertEqual(machine.requests, [0x20000108])
        self.assertEqual(machine.driven, [(1, 0, 0, 2)])

    def test_late_dma_response_is_discarded(self):
        machine = ReadMachine(latency=60)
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
        machine = ReadMachine(latency=5)
        machine.run(5, 0)
        for _ in range(100):
            if machine.pc == machine.labels["read_ready"]:
                break
            machine.run(1, 1, address=2)
        else:
            self.fail("DMA response was not received")
        machine.run(2, 1, address=2)
        machine.run(10, 0, mem_r=1, address=2)
        self.assertEqual(machine.driven, [])
        self.assertEqual(machine.directions, 0)


if __name__ == "__main__":
    unittest.main()
