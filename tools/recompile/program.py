"""The game's executable: an ELF file with PowerPC code and the names its authors gave to things."""
import pathlib
import struct


def signed(value, bits):
    return value - (1 << bits) if value >> (bits - 1) else value


class Program:
    """The parts of the ELF we need: symbols, functions and the targets of their switches."""

    def __init__(self, path):
        self.file = pathlib.Path(path).read_bytes()
        if self.file[:4] != b"\x7fELF" or self.file[18:20] != b"\x00\x14":
            raise SystemExit("not a PowerPC ELF file")
        (offset,), (count,) = self.unpack(">I", 32), self.unpack(">H", 48)
        self.sections = [self.unpack(">10I", offset + 40 * i) for i in range(count)]
        self.symbols, self.functions = {}, {}
        table = next(s for s in self.sections if s[1] == 2)
        strings = self.sections[table[6]][4]
        for at in range(table[4], table[4] + table[5], 16):
            name, value, size, info, _, section = self.unpack(">IIIBBH", at)
            end = self.file.index(b"\0", strings + name)
            text = self.file[strings + name:end].decode("latin1")
            if text and section:
                self.symbols.setdefault(text, value)
            if info & 15 == 2 and size and section < 0xFF00:
                self.functions[value] = (text, size)
        self.code = {}
        for section in self.sections:
            if section[1] == 1 and section[2] & 4 and section[3]:
                words = self.unpack(f">{section[5] // 4}I", section[4])
                self.code.update(zip(range(section[3], section[3] + section[5], 4), words))
        self.code_pointers = self.find_switch_targets()

    def find_switch_targets(self):
        """Words in data that point inside a function that jumps to a computed address.

        The libraries' switch tables have no relocations, so we look at the values. A number that
        only looks like an address does no harm: it adds a case that is never used.
        """
        inside = set()
        for start, (_, size) in self.functions.items():
            addresses = range(start, start + size, 4)
            if any(self.code[a] == 0x4E800420 for a in addresses):
                inside.update(addresses[1:])
        found = set()
        for section in self.sections:
            if section[1] == 1 and section[2] & 2 and not section[2] & 4 and section[3]:
                found.update(self.unpack(f">{section[5] // 4}I", section[4]))
        return found & inside

    def unpack(self, layout, at):
        return struct.unpack_from(layout, self.file, at)
