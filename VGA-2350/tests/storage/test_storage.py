"""Exercise production mailbox, diskio and SDK FatFs against sparse in-memory media."""
import ctypes as C
from collections import deque
import random
import struct
import sys
import unittest

lib = C.CDLL(sys.argv.pop(1))
transfer = C.CFUNCTYPE(C.c_uint8, C.c_uint, C.c_uint32, C.c_void_p)
lib.fake_card.argtypes = [C.c_uint32, transfer]
lib.storage_command.argtypes = [C.c_uint8, C.c_void_p, C.c_uint]
lib.storage_response.argtypes = [C.c_uint8]
lib.storage_response.restype = C.c_uint8
lib.fake_bus_write.argtypes = [C.c_uint8, C.c_uint8]
lib.fake_bus_read.argtypes = [C.c_uint8]
lib.fake_bus_read.restype = C.c_uint8
bank = lib.storage_response
u16 = lambda n: struct.pack("<H", n)
u32 = lambda n: struct.pack("<I", n)


class Card:
    def __init__(self, bits=16, almost_full=False):
        self.bits = bits
        self.clusters = 4096 if bits == 16 else 65536
        self.fatsz = ((self.clusters + 2) * (bits // 8) + 511) // 512
        reserved = 1 if bits == 16 else 32
        self.data = reserved + self.fatsz + (2 if bits == 16 else 0)
        self.size = self.data + self.clusters
        boot = bytearray(512)
        boot[:3] = b"\xeb\x3c\x90"
        boot[3:11] = b"MSDOS5.0"
        struct.pack_into("<HBHBH", boot, 11, 512, 1, reserved, 1, 32 if bits == 16 else 0)
        boot[21] = 0xf8
        if bits == 16:
            struct.pack_into("<H", boot, 19, self.size)
            struct.pack_into("<H", boot, 22, self.fatsz)
            boot[54:62] = b"FAT16   "
        else:
            struct.pack_into("<II", boot, 32, self.size, self.fatsz)
            struct.pack_into("<I", boot, 44, 2)
            boot[82:90] = b"FAT32   "
        boot[510:] = b"\x55\xaa"
        self.sectors = {0: boot}
        end = 0xffff if bits == 16 else 0x0fffffff
        fmt = "<H" if bits == 16 else "<I"
        for i in range(self.clusters + 2 if almost_full else 4):
            if almost_full and i == 4:
                continue
            pos = i * (bits // 8)
            sec = self.sectors.setdefault(reserved + pos // 512, bytearray(512))
            struct.pack_into(fmt, sec, pos % 512, end - 7 if i == 0 else end)
        self.subdir = self.data + 1  # cluster 3
        root = self.data if bits == 32 else self.data - 2
        ent = bytearray(512)
        ent[:11] = b"SUB        "
        ent[11] = 16
        ent[26:28] = u16(3)
        self.sectors[root] = ent
        self.hook = None
        self.writes = 0
        self.fn = transfer(self.io)
        lib.fake_card(self.size, self.fn)

    def io(self, kind, lba, ptr):
        if self.hook:
            return self.hook(kind)
        if kind < 2 and lba >= self.size:
            return 2
        if kind == 0:
            C.memmove(ptr, bytes(self.sectors.get(lba, bytes(512))), 512)
        if kind == 1:
            self.writes += 1
            self.sectors[lba] = bytearray(C.string_at(ptr, 512))
        return 0

    def independent_read(self):
        ent = self.sectors[self.subdir]
        assert ent[:11] == b"NEW     BIN"
        cluster = struct.unpack_from("<H", ent, 26)[0] | struct.unpack_from("<H", ent, 20)[0] << 16
        length = struct.unpack_from("<I", ent, 28)[0]
        out = bytearray()
        while len(out) < length:
            out.extend(self.sectors[self.data + cluster - 2])
            off = cluster * (self.bits // 8)
            fat = self.sectors[(1 if self.bits == 16 else 32) + off // 512]
            cluster = struct.unpack_from("<H" if self.bits == 16 else "<I", fat, off % 512)[0]
        return bytes(out[:length])


def submit(op, p=b""):
    lib.storage_command(op, p, len(p))


def select(i):
    submit(3, bytes([i]))
    return bank(6)


class Bus:
    def __init__(self):
        self.pending = deque()
        lib.fake_bus_init()
        lib.registers_poll_storage()

    def write(self, reg, value):
        self.pending.append((reg, value))

    def packet(self, op, payload=b""):
        for byte in bytes([27, 10, op, len(payload)]) + payload:
            self.write(0, byte)

    def drain(self):
        while self.pending:
            lib.fake_bus_write(*self.pending.popleft())

    def read(self, reg=14):
        return lib.fake_bus_read(reg)

    def reset(self):
        self.pending.clear()
        lib.fake_bus_reset()


class Storage(unittest.TestCase):
    def setUp(self):
        lib.storage_reset()
        lib.storage_poll()
        self.card = Card()

    def run_op(self, op, p=b"", error=0):
        submit(op, p)
        self.assertEqual(bank(4) & 3, 1)
        lib.storage_poll()
        self.assertEqual((bank(4) & 3, bank(5)), (3 if error else 2, error), f"op={op}")
        self.meta = bytes(select(i) for i in range(7))
        length = int.from_bytes(self.meta[:2], "little")
        result = bytearray()
        if length:
            submit(1, u16(0))
            for i in range(length):
                if i:
                    submit(2)
                result.append(bank(6))
        submit(0)
        return bytes(result)

    def upload(self, data):
        self.run_op(24)
        for i in range(0, len(data), 128):
            self.run_op(25, u16(i) + data[i:i+128])

    def test_cached_readback(self):
        rng = random.Random(0x65C02)
        path = b"/SUB/NEW.BIN"
        sizes = (1, 127, 128, 129, 511, 512, 513, 629, 1024, 4096)
        for size in sizes:
            with self.subTest(size=size):
                self.card = Card(16 if size < 512 else 32)
                data = bytes(rng.randrange(256) for _ in range(size))
                self.run_op(32)
                self.run_op(35, path)
                for pos in range(0, size, 512):
                    chunk = data[pos:pos+512]
                    self.upload(chunk)
                    self.run_op(38, u16(len(chunk)))
                self.run_op(33)
                self.assertEqual(self.card.independent_read(), data)

                bus = Bus()
                self.assertEqual(bus.read(15), 0xa6)

                def fence():
                    previous = bus.read(15)
                    token = 0xf0 if previous != 0xf0 else 0xf1
                    bus.write(15, token)
                    self.assertEqual(bus.read(15), previous)
                    bus.drain()
                    self.assertEqual(bus.read(15), token)

                def complete(op, payload=b""):
                    bus.packet(op, payload)
                    bus.write(14, 4)
                    fence()
                    self.assertEqual(bus.read() & 3, 1)
                    lib.registers_poll_storage()
                    self.assertEqual(bus.read() & 3, 2)

                complete(32)
                bus.packet(0)
                complete(34, path)
                actual = bytearray()
                for pos in range(0, size, 512):
                    expected = data[pos:pos+512]
                    bus.packet(0)
                    complete(37, u16(512))
                    bus.packet(3, b"\x00")
                    bus.write(14, 6)
                    fence()
                    meta = bytearray([bus.read()])
                    for index in range(1, 5):
                        bus.packet(3, bytes([index]))
                        bus.drain()  # Immediate cache read once the last write is consumed.
                        meta.append(bus.read())
                    length = len(expected)
                    self.assertEqual(meta, u16(length) * 2 + bytes([pos + length == size]))
                    bus.packet(1, u16(length - 1))
                    bus.drain()
                    self.assertEqual(bus.read(), expected[-1])
                    bus.packet(1, u16(0))
                    fence()
                    for i in range(length):
                        if i:
                            bus.packet(2)
                            if i % 2:
                                fence()
                            else:
                                bus.drain()
                        actual.append(bus.read())
                self.assertEqual(bytes(actual), data)
                bus.packet(0)
                complete(37, u16(1))
                bus.write(14, 6)
                for index, value in enumerate((0, 0, 0, 0, 1)):
                    bus.packet(3, bytes([index]))
                    fence()
                    self.assertEqual(bus.read(), value)
                bus.packet(0)
                bus.write(14, 4)
                bus.drain()
                self.assertEqual(bus.read(), 8)

                complete(43, b"/SUB")
                bus.packet(0)
                complete(44)
                bus.packet(3, b"\x00")
                bus.write(14, 6)
                fence()
                self.assertEqual(bus.read(), 12)
                bus.packet(1, u16(0))
                fence()
                entry = bytearray([bus.read()])
                for _ in range(11):
                    bus.packet(2)
                    fence()
                    entry.append(bus.read())
                self.assertEqual(entry[1:], u32(size) + b"NEW.BIN")
                bus.packet(0)
                bus.write(15, 0xf2)
                bus.drain()
                self.assertEqual(bus.read(15), 0xa6)
                self.run_op(33)

    def test_cached_reset_during_io(self):
        bus = Bus()
        bus.packet(17)
        bus.write(14, 4)
        bus.drain()
        lib.registers_poll_storage()
        self.assertEqual(bus.read(), 6)
        bus.packet(0)
        bus.packet(19, u32(0))
        bus.write(15, 0xf0)
        bus.drain()
        self.assertEqual(bus.read(), 5)

        reset_reads = []

        def interrupt(kind):
            bus.reset()
            reset_reads.append(bus.read(15))
            bus.write(14, 4)
            bus.drain()
            reset_reads.append(bus.read())
            return 7

        self.card.hook = interrupt
        lib.registers_poll_storage()
        self.card.hook = None
        self.assertEqual(reset_reads, [0xa6, 0])
        self.assertEqual(bus.read(), 0)
        lib.registers_poll_storage()
        bus.packet(16)
        bus.drain()
        self.assertEqual(bus.read(), 1)
        lib.registers_poll_storage()
        self.assertEqual(bus.read(), 2)
        bus.packet(0)
        bus.packet(19, u32(0))
        bus.drain()
        lib.registers_poll_storage()
        self.assertEqual(bus.read(), 3)
        bus.write(14, 5)
        bus.drain()
        self.assertEqual(bus.read(), 2)

    def test_raw(self):
        last = u32(self.card.size - 1)
        data = bytes(range(256)) * 2
        self.assertEqual(self.run_op(17), u32(self.card.size))
        self.run_op(32, error=2)
        self.run_op(24)
        self.run_op(25, u16(0) + data[:128])
        self.run_op(25, u16(510) + b"ABC", error=3)
        self.run_op(20, last, error=4)
        self.assertEqual(self.card.writes, 0)
        self.upload(data)
        self.run_op(20, last)
        self.run_op(20, last, error=4)
        self.assertEqual(self.run_op(19, last), data)
        self.run_op(20, last, error=4)
        self.run_op(19, u32(self.card.size), error=3)
        self.run_op(18)
        self.run_op(19, last, error=2)

    def test_mailbox_and_reset_mid_io(self):
        self.run_op(17)
        submit(19, u32(0))
        submit(20, u32(0))
        self.assertEqual(bank(4), 0x85)
        lib.storage_poll()
        submit(1, u16(510))
        self.assertEqual(bank(6), 0x55)
        submit(20, u32(0))
        self.assertEqual(bank(6), 0x55)
        submit(2)
        self.assertEqual(bank(6), 0xaa)
        submit(0)

        def interrupt(kind):
            lib.storage_reset()
            submit(16)
            return 7
        self.card.hook = interrupt
        submit(19, u32(0))
        lib.storage_poll()
        self.assertEqual(bank(4), 1)
        self.card.hook = None
        lib.storage_poll()  # deferred discard
        lib.storage_poll()  # new-generation probe
        self.assertEqual(bank(4), 2)
        self.assertEqual(select(6), 0)
        submit(0)
        self.run_op(20, u32(0), error=2)

    def test_files(self):
        for bits in (16, 32):
            with self.subTest(bits=bits):
                self.card = Card(bits)
                self.run_op(32)
                self.run_op(17, error=2)
                self.run_op(19, u32(0), error=2)
                for bad in [b"REL", b"/../X", b"/SUB/X.", b"/X\0Y", b"/1234567890123", b"/A//B", b"/x.long"]:
                    self.run_op(35, bad, error=5)
                path = b"/SUB/NEW.BIN"
                data = bytes(range(100)) * 6
                self.run_op(35, path)
                self.upload(data[:480])
                self.run_op(38, u16(480))
                self.run_op(40)
                self.run_op(41)
                self.run_op(35, path, error=8)
                self.assertEqual(self.meta[5], 8)  # FR_EXIST
                self.run_op(36, path)
                self.upload(data[480:])
                self.run_op(38, u16(120))
                self.run_op(33)  # implicit sync + close
                self.assertEqual(self.card.independent_read(), data)
                self.run_op(32)
                ent = self.run_op(42, path)
                self.assertEqual(ent[1:], u32(600) + b"NEW.BIN")
                self.run_op(43, b"/SUB")
                self.run_op(34, path)
                self.assertEqual(self.run_op(44), ent)
                self.assertEqual(self.run_op(44), b"")
                self.assertEqual(self.meta[4], 2)
                self.run_op(45)
                self.run_op(39, u32(480))
                self.assertEqual(self.run_op(37, u16(512)), data[480:])
                self.assertEqual(self.meta[2:5], u16(120) + b"\1")
                self.run_op(37, u16(1))
                self.assertEqual(self.meta[2:5], b"\0\0\1")
                self.run_op(33)

    def test_12_3_names(self):
        for bits in (16, 32):
            with self.subTest(bits=bits):
                self.card = Card(bits)
                self.run_op(32)
                names = [b"ABCDEFGH1234.BIN", b"ABCDEFGH1235.BIN"]
                for i, name in enumerate(names):
                    self.run_op(35, b"/SUB/" + name)
                    self.upload(bytes([i+1])*17)
                    self.run_op(38, u16(17))
                    self.run_op(41)
                self.run_op(35, b"/SUB/" + names[0].lower(), error=8)
                for i, name in enumerate(names):
                    self.assertEqual(self.run_op(42, b"/SUB/"+name)[1:],u32(17)+name)
                    self.run_op(34, b"/SUB/"+name.lower())
                    self.assertEqual(self.run_op(37,u16(32)), bytes([i+1])*17)
                    self.run_op(41)
                self.run_op(43,b"/SUB")
                self.assertEqual(self.run_op(44)[5:],names[0])
                self.assertEqual(self.run_op(44)[5:],names[1])
                self.assertEqual(self.run_op(44),b"")
                self.run_op(45)
                self.run_op(33)

    def test_short_and_full(self):
        self.card = Card(almost_full=True)
        self.run_op(32)
        self.run_op(35, b"/SUB/NEW.BIN")
        self.upload(b"a")
        self.run_op(38, u16(1))
        self.upload(bytes(512))
        self.run_op(38, u16(512), error=11)
        self.assertEqual(self.meta[2:4], u16(511))
        self.upload(b"a")
        self.run_op(38, u16(1), error=10)
        self.assertEqual(self.meta[2:4], u16(0))

    def test_remove_file(self):
        for bits in (16, 32):
            with self.subTest(bits=bits):
                self.card = Card(bits)
                self.run_op(46, b"/PGADEMO.TXT", error=2)
                self.run_op(32)
                path = b"/PGADEMO.TXT"
                self.run_op(35, path)
                self.upload(b"original")
                self.run_op(38, u16(8))
                self.run_op(46, path, error=6)
                self.run_op(41)
                self.run_op(43, b"/")
                self.run_op(46, path, error=6)
                self.run_op(45)
                self.run_op(46, b"/", error=5)
                self.run_op(46, b"/../PGADEMO.TXT", error=5)
                self.run_op(46, b"/SUB", error=12)
                self.assertEqual(self.run_op(42, path)[1:], u32(8) + b"PGADEMO.TXT")
                self.run_op(46, path)
                self.run_op(33)
                self.run_op(32)
                self.run_op(42, path, error=8)
                self.assertEqual(self.meta[5], 4)
                self.run_op(46, path, error=8)
                self.assertEqual(self.meta[5], 4)
                self.run_op(35, path)
                self.upload(b"replacement")
                self.run_op(38, u16(11))
                self.run_op(41)
                self.run_op(33)
                self.run_op(32)
                self.run_op(34, path)
                self.assertEqual(self.run_op(37, u16(20)), b"replacement")
                self.run_op(33)

    def test_rename_file(self):
        for bits in (16, 32):
            with self.subTest(bits=bits):
                self.card = Card(bits)
                old = b"/OLD.BIN"
                new = b"/SUB/LONGFILENAME.BIN"
                packet = old + b"\0" + new
                self.run_op(47, packet, error=2)
                self.run_op(32)
                self.run_op(35, old)
                self.upload(b"original")
                self.run_op(38, u16(8))
                self.run_op(47, packet, error=6)
                self.run_op(41)
                self.run_op(43, b"/")
                self.run_op(47, packet, error=6)
                self.run_op(45)
                for bad in (old, packet + b"\0", b"/\0" + new, old + b"\0/"):
                    self.run_op(47, bad, error=5)
                self.run_op(47, b"/SUB\0/NEWDIR", error=12)
                self.run_op(35, new)
                self.run_op(41)
                self.run_op(47, packet, error=8)
                self.assertEqual(self.meta[5], 8)
                self.run_op(46, new)
                self.run_op(47, packet)
                self.run_op(42, old, error=8)
                self.assertEqual(self.meta[5], 4)
                self.assertEqual(self.run_op(42, new)[1:], u32(8) + b"LONGFILENAME.BIN")
                self.run_op(34, new)
                self.assertEqual(self.run_op(37, u16(20)), b"original")
                self.run_op(33)

    def test_directories(self):
        for bits in (16, 32):
            with self.subTest(bits=bits):
                self.card = Card(bits)
                self.run_op(48, b"/NEWDIRECTORY", error=2)
                self.run_op(32)
                self.run_op(48, b"/", error=5)
                self.run_op(49, b"/", error=5)
                self.run_op(48, b"/NEWDIRECTORY")
                self.assertTrue(self.run_op(42, b"/NEWDIRECTORY")[0] & 16)
                self.run_op(48, b"/NEWDIRECTORY", error=8)
                self.assertEqual(self.meta[5], 8)
                self.run_op(48, b"/NEWDIRECTORY/CHILD")
                self.run_op(35, b"/NEWDIRECTORY/CHILD/FILE.TXT")
                self.run_op(49, b"/NEWDIRECTORY/CHILD", error=6)
                self.run_op(41)
                self.run_op(49, b"/NEWDIRECTORY/CHILD", error=8)
                self.assertEqual(self.meta[5], 7)
                self.run_op(49, b"/NEWDIRECTORY/CHILD/FILE.TXT", error=5)
                self.run_op(46, b"/NEWDIRECTORY/CHILD/FILE.TXT")
                self.run_op(49, b"/NEWDIRECTORY/CHILD")
                self.run_op(49, b"/NEWDIRECTORY")
                self.run_op(33)
                self.run_op(32)
                self.run_op(42, b"/NEWDIRECTORY", error=8)
                self.run_op(33)

    def test_remove_read_only_file(self):
        for bits in (16, 32):
            with self.subTest(bits=bits):
                self.card = Card(bits)
                self.run_op(32)
                path = b"/KEEP.TXT"
                self.run_op(35, path)
                self.upload(b"keep")
                self.run_op(38, u16(4))
                self.run_op(41)
                self.run_op(33)
                root = self.card.data if bits == 32 else self.card.data - 2
                self.card.sectors[root][32 + 11] |= 1
                self.run_op(32)
                self.run_op(46, path, error=8)
                self.assertEqual(self.meta[5], 7)
                self.run_op(47, path + b"\0/OTHER.TXT", error=8)
                self.assertEqual(self.meta[5], 7)
                self.run_op(34, path)
                self.assertEqual(self.run_op(37, u16(4)), b"keep")
                self.run_op(33)

    def test_failed_sync_removal_and_bad_frames(self):
        self.run_op(25, bytes(131), error=1)
        self.run_op(32)
        self.run_op(35, b"/NEW.BIN")
        self.card.hook = lambda kind: 3
        self.run_op(33, error=7)
        self.assertEqual(self.meta[5:], bytes([1, 3]))  # FR_DISK_ERR + SD_TIMEOUT
        self.assertEqual(bank(4), 0)
        self.run_op(20, u32(0), error=2)
        lib.fake_card(0, self.card.fn)
        self.run_op(16, error=7)
        self.assertEqual(self.meta[6], 3)

    def test_reject_fat12(self):
        b = self.card.sectors[0]
        b[19:21] = u16(2048)
        self.run_op(32, error=9)
        self.run_op(19, u32(0), error=2)


if __name__ == "__main__":
    unittest.main()
