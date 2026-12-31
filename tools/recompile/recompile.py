"""Translates the game's program (PowerPC) to C, one function at a time.

    python recompile.py <spyro06.elf> <output folder>

The ELF comes from the player's own disc: `ember-extract extract <image> <folder> "*.elf"`.
The output is the game's code in another form, so it is copyrighted like the original: keep it out
of the repository. This is an experiment; docs/feasibility.md explains what it is for.
"""
import argparse
import bisect
import collections
import pathlib
import re
import struct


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


def signed(value, bits):
    return value - (1 << bits) if value >> (bits - 1) else value


def mask(begin, end):
    left, right = 0xFFFFFFFF >> begin, 0xFFFFFFFF << (31 - end) & 0xFFFFFFFF
    return left & right if begin <= end else left | right


LOADS = {32: "load32", 34: "load8", 40: "load16", 42: "(uint32_t)(int16_t)load16"}
STORES = {36: "store32", 38: "store8", 44: "store16"}
INDEXED_LOADS = {23: "load32", 87: "load8", 279: "load16", 343: "(uint32_t)(int16_t)load16",
                 55: "load32", 119: "load8", 311: "load16"}
INDEXED_STORES = {151: "store32", 215: "store8", 407: "store16", 183: "store32", 247: "store8",
                  439: "store16"}
# rA = f(rS, rB)
LOGIC = {444: "{s} | {b}", 28: "{s} & {b}", 316: "{s} ^ {b}", 60: "{s} & ~{b}",
         124: "~({s} | {b})", 284: "~({s} ^ {b})", 412: "{s} | ~{b}", 476: "~({s} & {b})",
         954: "(uint32_t)(int8_t){s}", 922: "(uint32_t)(int16_t){s}", 26: "leading_zeros({s})",
         24: "({b} & 63) > 31 ? 0 : {s} << ({b} & 31)",
         536: "({b} & 63) > 31 ? 0 : {s} >> ({b} & 31)",
         792: "shift_right_signed(c, {s}, {b} & 63)"}
# rD = f(rA, rB)
ARITHMETIC = {266: "{a} + {b}", 40: "{b} - {a}", 235: "{a} * {b}", 104: "0u - {a}",
              10: "add_carry(c, {a}, {b}, 0)", 8: "add_carry(c, ~{a}, {b}, 1)",
              138: "add_carry(c, {a}, {b}, c->carry)", 136: "add_carry(c, ~{a}, {b}, c->carry)",
              202: "add_carry(c, {a}, 0, c->carry)", 200: "add_carry(c, ~{a}, 0, c->carry)",
              234: "add_carry(c, {a}, 0xFFFFFFFFu, c->carry)",
              75: "(uint32_t)((int64_t)(int32_t){a} * (int32_t){b} >> 32)",
              11: "(uint32_t)((uint64_t){a} * {b} >> 32)",
              491: "divide_signed({a}, {b})", 459: "{b} ? {a} / {b} : 0"}
# Shared by the single, double and paired forms. fma() rounds once, like the console.
FLOAT = {18: "{a} / {b}", 20: "{a} - {b}", 21: "{a} + {b}", 25: "{a} * {c}",
         24: "1.0 / {b}", 26: "reciprocal_root({b})", 23: "{a} >= 0 ? {c} : {b}",
         28: "fma({a}, {c}, -{b})", 29: "fma({a}, {c}, {b})",
         30: "-fma({a}, {c}, -{b})", 31: "-fma({a}, {c}, {b})"}
FLOAT_MOVES = {72: "{b}", 40: "-{b}", 264: "fabs({b})", 136: "-fabs({b})"}
# Cache and ordering hints. They do nothing on PC.
NOTHING = {(31, x) for x in (598, 86, 54, 470, 982, 278, 246, 854)} | {(19, 150)}


FRAME_KINDS = {"step", "keep", "blend", "noise", "speed", "part", "count", "video", "wait",
               "whole", "least"}


def read_frame_steps(path, program):
    """The instructions in frame_steps.txt: {address: (kind, register or None)}."""
    starts = {name: address for address, (name, _) in program.functions.items()}
    steps = {}
    for number, line in enumerate(path.read_text("utf-8").splitlines(), 1):
        words = line.split("#")[0].split()
        if not words:
            continue
        name, _, offset = words[0].rpartition("+")
        if name not in starts or len(words) < 2 or words[1] not in FRAME_KINDS:
            raise SystemExit(f"{path}:{number}: not understood")
        address = starts[name] + int(offset, 16)
        steps[address] = (words[1], int(words[2][1:]) if len(words) > 2 else None)
    return steps


class Translator:
    def __init__(self, program, frame_steps=None):
        self.program = program
        self.frame_steps = frame_steps or {}
        self.missing = collections.Counter()
        self.waits = 0
        self.starts = dict(program.functions)
        self.add_inner_entries()

    def add_inner_entries(self):
        """Some calls land in the middle of a function, such as the shared register savers."""
        order = sorted(self.starts)
        for address, word in self.program.code.items():
            if word >> 26 != 18:
                continue
            target = (address + signed(word & 0x3FFFFFC, 26)) & 0xFFFFFFFF
            index = bisect.bisect_right(order, target) - 1
            if index < 0 or target in self.starts:
                continue
            owner = order[index]
            end = owner + self.program.functions[owner][1]
            inside_itself = owner <= address < end and not word & 1
            if target < end and not inside_itself:
                self.starts[target] = (self.starts[owner][0] + f"+{target - owner:#x}", end - target)

    def function(self, start):
        name, size = self.starts[start]
        end = start + size
        words = [(a, self.program.code[a]) for a in range(start, end, 4)]
        labels, body = set(), []
        for address, word in words:
            code = self.instruction(address, word, start, end, labels)
            if address in self.frame_steps:
                code = self.any_frame_rate(address, word, code)
            body.append((address, code))
        jumps = [t for t in range(start, end, 4) if t in self.program.code_pointers and t != start]
        if any(w & 0xFC0007FF == 0x4C000420 for _, w in words):  # bctr: a switch, or a tail call
            labels.update(jumps)
        self.mark_waits(body)
        lines = [f"/* {name.replace('*/', '')} */", f"void f_{start:08X}(Cpu* c) {{"]
        for address, code in body:
            if address in labels:
                lines.append(f"L_{address:08X}:;")
            lines.append("    " + code)
        last = words[-1][1]
        if not (last >> 26 == 18 and not last & 1 or last in (0x4E800020, 0x4E800420)):
            lines.append(f"    CALL(0x{end:08X}u);" if end in self.starts
                         else f'    unsupported(c, 0x{end:08X}u, "ran past the end");')
        lines.append("}\n")
        return "\n".join(lines)

    def any_frame_rate(self, address, word, code):
        """Makes an instruction listed in frame_steps.txt depend on the length of the frame."""
        kind, register = self.frame_steps[address]
        if register is None:
            register = word >> 21 & 31
        value = f"c->f[{register}][0]"
        if kind == "count" and word >> 26 == 14:
            return code.replace(" + ", " + g_new_count * ", 1)
        if kind == "count" and ("CALL(" in code or "call_address(" in code):
            return f"if (g_new_count) {{ {code} }} else c->r[3] = 0;"
        if kind == "wait" and word >> 26 == 52:
            return f"{value} = each_frame_wait({value}); {code}"
        if kind == "part" and word >> 26 == 52:
            return code.replace(value, f"part_of_change(loadf(c, ea), {value})")
        if kind not in ("count", "part", "wait") and value + " = " in code or word >> 26 == 63:
            return f"{code} {value} = c->f[{register}][1] = each_frame_{kind}({value});"
        raise SystemExit(f"{address:08X}: cannot make this instruction a '{kind}'")

    def mark_waits(self, body):
        """Some loops only look at memory until an interrupt changes it. Let ours happen there."""
        places = {address: i for i, (address, _) in enumerate(body)}
        for i, (address, code) in enumerate(body):
            jump = re.search(r"goto L_(\w+);", code)
            if not jump or int(jump[1], 16) > address or "switch" in code:
                continue
            loop = [text for _, text in body[places[int(jump[1], 16)]:i + 1]]
            if not any("= load" in text for text in loop):
                continue
            if any(re.search(r"store|CALL|call_address|ctr|unsupported|return", t) for t in loop):
                continue
            # If it also counts, or follows a list, then it is doing something.
            written, carried = set(), set()
            for text in loop:
                targets = set(re.findall(r"(c->[rf]\[\d+\])(?:\[\d\])? = ", text))
                used = re.sub(r"c->[rf]\[\d+\](?:\[\d\])? = ", "", text)
                carried |= set(re.findall(r"c->[rf]\[\d+\]", used)) - written
                written |= targets
            if not carried & written:
                body[i] = (address, code.replace("goto", "wait_for_change(c); goto"))
                self.waits += 1

    def branch_to(self, target, start, end, labels):
        if start <= target < end:
            labels.add(target)
            return f"goto L_{target:08X};"
        return self.call(target) + " return;"

    def call(self, target):
        if target in self.starts:
            return f"CALL(0x{target:08X}u);"
        return f"call_address(c, 0x{target:08X}u);"

    @staticmethod
    def condition(word):
        options, bit = word >> 21 & 31, word >> 16 & 31
        tests = []
        if not options & 4:
            tests.append(f"--c->ctr {'==' if options & 2 else '!='} 0")
        if not options & 16:
            tests.append(f"{'' if options & 8 else '!'}CR_BIT({bit})")
        return " && ".join(tests)

    def instruction(self, address, w, start, end, labels):
        op, d, a, b = w >> 26, w >> 21 & 31, w >> 16 & 31, w >> 11 & 31
        extended, unsigned, offset = w >> 1 & 0x3FF, w & 0xFFFF, signed(w & 0xFFFF, 16)
        rd, ra, rb = f"c->r[{d}]", f"c->r[{a}]", f"c->r[{b}]"
        base = ra if a else "0u"
        literal = f"{offset & 0xFFFFFFFF:#x}u"
        after = f"0x{address + 4:08X}u"
        record = f" c->cr[0] = compare_signed((int32_t){{}}, 0);" if w & 1 else ""

        if (op, extended) in NOTHING:
            return ";"

        def unknown():
            self.missing[(op, extended) if op in (4, 19, 31, 59, 63) else (op,)] += 1
            return f'unsupported(c, 0x{address:08X}u, "{w:08X}");'

        # Branches
        if op == 18:
            target = (signed(w & 0x3FFFFFC, 26) + (0 if w & 2 else address)) & 0xFFFFFFFF
            if w & 1:
                return f"c->lr = {after}; {self.call(target)}"
            return self.branch_to(target, start, end, labels)
        if op == 16:
            target = (signed(w & 0xFFFC, 16) + (0 if w & 2 else address)) & 0xFFFFFFFF
            test = self.condition(w)
            action = (f"c->lr = {after}; {self.call(target)}" if w & 1
                      else self.branch_to(target, start, end, labels))
            return f"if ({test}) {{ {action} }}" if test else action
        if op == 19 and extended in (16, 528):
            test = self.condition(w)
            if w & 1:
                where = "c->lr" if extended == 16 else "c->ctr"
                action = f"{{ uint32_t t = {where}; c->lr = {after}; call_address(c, t); }}"
            elif extended == 16:
                action = "return;"
            else:
                inner = [t for t in range(start + 4, end, 4) if t in self.program.code_pointers]
                cases = " ".join(f"case 0x{t:08X}u: goto L_{t:08X};" for t in inner)
                action = f"switch (c->ctr) {{ {cases} default: call_address(c, c->ctr); return; }}"
            return f"if ({test}) {{ {action} }}" if test else action
        if op == 19:
            logic = {193: "{x} ^ {y}", 449: "{x} | {y}", 257: "{x} & {y}", 289: "!({x} ^ {y})",
                     33: "!({x} | {y})", 129: "{x} & !{y}", 417: "{x} | !{y}", 225: "!({x} & {y})"}
            if extended in logic:
                value = logic[extended].format(x=f"CR_BIT({a})", y=f"CR_BIT({b})")
                return f"set_cr_bit(c, {d}, {value});"
            if extended == 0:
                return f"c->cr[{d >> 2}] = c->cr[{a >> 2}];"

        # Integers with a constant
        simple = {14: f"{rd} = {base} + {literal};",
                  15: f"{rd} = {base} + {unsigned << 16:#x}u;",
                  7: f"{rd} = {ra} * {literal};",
                  8: f"{rd} = add_carry(c, ~{ra}, {literal}, 1);",
                  12: f"{rd} = add_carry(c, {ra}, {literal}, 0);",
                  13: f"{rd} = add_carry(c, {ra}, {literal}, 0); "
                      f"c->cr[0] = compare_signed((int32_t){rd}, 0);",
                  10: f"c->cr[{d >> 2}] = compare_unsigned({ra}, {unsigned:#x}u);",
                  11: f"c->cr[{d >> 2}] = compare_signed((int32_t){ra}, (int32_t){literal});",
                  24: f"{ra} = {rd} | {unsigned:#x}u;", 25: f"{ra} = {rd} | {unsigned << 16:#x}u;",
                  26: f"{ra} = {rd} ^ {unsigned:#x}u;", 27: f"{ra} = {rd} ^ {unsigned << 16:#x}u;",
                  28: f"{ra} = {rd} & {unsigned:#x}u; c->cr[0] = compare_signed((int32_t){ra}, 0);",
                  29: f"{ra} = {rd} & {unsigned << 16:#x}u; "
                      f"c->cr[0] = compare_signed((int32_t){ra}, 0);"}
        if op in simple:
            return simple[op]
        if op in (20, 21, 23):
            m = mask(w >> 6 & 31, w >> 1 & 31)
            turned = f"rotate({rd}, {rb if op == 23 else b})"
            value = f"{turned} & {m:#x}u"
            if op == 20:
                value = f"({value}) | ({ra} & {m ^ 0xFFFFFFFF:#x}u)"
            return f"{ra} = {value};" + record.format(ra)

        # Memory. Odd opcodes also update the base register.
        update = op & 1
        where = f"{ra} + {literal}" if update or a else literal
        if op & ~1 in LOADS and op < 48:
            value = LOADS[op & ~1] + "(c, ea)"
            return f"{{ uint32_t ea = {where}; {rd} = {value};{f' {ra} = ea;' if update else ''} }}"
        if op & ~1 in STORES:
            return (f"{{ uint32_t ea = {where}; {STORES[op & ~1]}(c, ea, {rd});"
                    f"{f' {ra} = ea;' if update else ''} }}")
        if op in (46, 47):
            where = f"{base} + {literal}"
            action = (f"c->r[i] = load32(c, ea + 4 * (i - {d}));" if op == 46
                      else f"store32(c, ea + 4 * (i - {d}), c->r[i]);")
            return f"{{ uint32_t ea = {where}, i; for (i = {d}; i < 32; ++i) {action} }}"
        if 48 <= op <= 55:
            tail = f" {ra} = ea;" if update else ""
            action = {48: f"c->f[{d}][0] = c->f[{d}][1] = loadf(c, ea);",
                      50: f"c->f[{d}][0] = loadd(c, ea);", 52: f"storef(c, ea, c->f[{d}][0]);",
                      54: f"stored(c, ea, c->f[{d}][0]);"}[op & ~1]
            return f"{{ uint32_t ea = {where}; {action}{tail} }}"
        if op in (56, 57, 60, 61):
            short = f"{signed(w & 0xFFF, 12) & 0xFFFFFFFF:#x}u"
            where = f"{ra if op & 1 else base} + {short}"
            verb = "load_pair" if op < 60 else "store_pair"
            tail = f" {ra} = ea;" if op & 1 else ""
            return (f"{{ uint32_t ea = {where}; {verb}(c, {d}, ea, {w >> 15 & 1}, {w >> 12 & 7});"
                    f"{tail} }}")

        if op == 31:
            return self.integer(w, extended, rd, ra, rb, base, a, b, d, record) or unknown()
        if op in (4, 59, 63):
            return self.floating(w, op, extended, d, a, b, base, rb) or unknown()
        return unknown()

    @staticmethod
    def integer(w, extended, rd, ra, rb, base, a, b, d, record):
        if extended in LOGIC:
            return f"{ra} = {LOGIC[extended].format(s=rd, b=rb)};" + record.format(ra)
        if extended == 824:
            return f"{ra} = shift_right_signed(c, {rd}, {b});" + record.format(ra)
        if extended in ARITHMETIC:
            return f"{rd} = {ARITHMETIC[extended].format(a=ra, b=rb)};" + record.format(rd)
        if extended == 0:
            return f"c->cr[{d >> 2}] = compare_signed((int32_t){ra}, (int32_t){rb});"
        if extended == 32:
            return f"c->cr[{d >> 2}] = compare_unsigned({ra}, {rb});"
        where = f"{{ uint32_t ea = {base} + {rb}; "
        tail = f" {ra} = ea; }}" if extended in (55, 119, 311, 183, 247, 439) else " }"
        if extended in INDEXED_LOADS:
            return f"{where}{rd} = {INDEXED_LOADS[extended]}(c, ea);{tail}"
        if extended in INDEXED_STORES:
            return f"{where}{INDEXED_STORES[extended]}(c, ea, {rd});{tail}"
        floats = {535: f"c->f[{d}][0] = c->f[{d}][1] = loadf(c, ea);",
                  599: f"c->f[{d}][0] = loadd(c, ea);", 663: f"storef(c, ea, c->f[{d}][0]);",
                  727: f"stored(c, ea, c->f[{d}][0]);"}
        if extended in floats:
            return where + floats[extended] + tail
        if extended == 1014:
            return f"ZERO_BLOCK(c, {base} + {rb});"
        if extended == 19:
            return (f"{{ uint32_t v = 0, i; for (i = 0; i < 8; ++i) v = v << 4 | c->cr[i]; "
                    f"{rd} = v; }}")
        if extended == 144:
            fields = [i for i in range(8) if w >> 12 & 0x80 >> i]
            return " ".join(f"c->cr[{i}] = (uint8_t)({rd} >> {28 - 4 * i} & 15);" for i in fields)
        if extended in (339, 467):
            number = (w >> 16 & 31) | (w >> 11 & 31) << 5
            name = {8: "c->lr", 9: "c->ctr"}.get(number, f"c->spr[{number}]")
            if 912 <= number < 920:
                name = f"c->gqr[{number - 912}]"
            if number == 1:
                return (f"{rd} = c->carry << 29;" if extended == 339
                        else f"c->carry = {rd} >> 29 & 1;")
            return f"{rd} = {name};" if extended == 339 else f"{name} = {rd};"
        return None

    @staticmethod
    def floating(w, op, extended, d, a, b, base, rb):
        k, short = w >> 6 & 31, extended & 31
        paired = op == 4

        def lane(i, template, second=None):
            fields = {"a": f"c->f[{a}][{i}]", "b": f"c->f[{b}][{i}]", "c": f"c->f[{k}][{i}]"}
            fields.update(second or {})
            return template.format(**fields)

        def pair(first, other):
            return (f"{{ double x = (float)({first}), y = (float)({other}); "
                    f"c->f[{d}][0] = x; c->f[{d}][1] = y; }}")

        if paired:
            if extended & 63 in (6, 7, 38, 39):
                verb = "load_pair" if extended & 1 == 0 else "store_pair"
                tail = f" c->r[{a}] = ea;" if extended & 32 else ""
                return (f"{{ uint32_t ea = {base} + {rb}; "
                        f"{verb}(c, {d}, ea, {w >> 10 & 1}, {w >> 7 & 7});{tail} }}")
            if extended in (528, 560, 592, 624):
                choice = extended - 528 >> 5
                return pair(f"c->f[{a}][{choice >> 1}]", f"c->f[{b}][{choice & 1}]")
            if extended in FLOAT_MOVES:
                return pair(*(lane(i, FLOAT_MOVES[extended]) for i in (0, 1)))
            if extended in (0, 32, 64, 96):
                i = extended >> 6
                return f"c->cr[{d >> 2}] = compare_float(c->f[{a}][{i}], c->f[{b}][{i}]);"
            if extended == 1014:
                return f"ZERO_BLOCK(c, {base} + {rb});"
            if short in (12, 13, 14, 15):  # one number of the pair multiplies both
                factor = {"c": f"c->f[{k}][{short & 1}]"}
                template = FLOAT[25 if short < 14 else 29]
                return pair(*(lane(i, template, factor) for i in (0, 1)))
            if short == 10:
                return pair(f"c->f[{a}][0] + c->f[{b}][1]", f"c->f[{k}][1]")
            if short == 11:
                return pair(f"c->f[{k}][0]", f"c->f[{a}][0] + c->f[{b}][1]")
            if short in FLOAT:
                return pair(*(lane(i, FLOAT[short]) for i in (0, 1)))
            return None

        if op == 59:
            if short in FLOAT:
                return f"c->f[{d}][0] = c->f[{d}][1] = (float)({lane(0, FLOAT[short])});"
            return None
        if extended in (0, 32):
            return f"c->cr[{d >> 2}] = compare_float(c->f[{a}][0], c->f[{b}][0]);"
        if extended in FLOAT_MOVES:
            return f"c->f[{d}][0] = {lane(0, FLOAT_MOVES[extended])};"
        if extended == 12:
            return f"c->f[{d}][0] = c->f[{d}][1] = (float)c->f[{b}][0];"
        if extended in (14, 15):
            value = f"c->f[{b}][0]"
            return f"c->f[{d}][0] = to_integer({value if extended == 15 else f'rint({value})'});"
        if extended == 583:
            return f"{{ uint64_t v = c->fpscr; memcpy(&c->f[{d}][0], &v, 8); }}"
        if extended == 711:
            return f"{{ uint64_t v; memcpy(&v, &c->f[{b}][0], 8); c->fpscr = (uint32_t)v; }}"
        if extended in (38, 70):
            verb = "|=" if extended == 38 else "&= ~"
            return f"c->fpscr {verb} {0x80000000 >> d:#x}u;"
        if short in FLOAT:
            return f"c->f[{d}][0] = {lane(0, FLOAT[short])};"
        return None


def save(path, text):
    """Leaves files that did not change alone, so they are not compiled again."""
    if not path.exists() or path.read_text("utf-8") != text:
        path.write_text(text, "utf-8")


def write(program, translator, folder, files):
    folder.mkdir(parents=True, exist_ok=True)
    order = sorted(translator.starts)
    size = len(order) // files + 1
    for i in range(files):
        parts = [translator.function(a) for a in order[i * size:(i + 1) * size]]
        save(folder / f"game_{i:03}.c", '#include "runtime/ppc.h"\n\n' + "\n".join(parts))

    declarations = "\n".join(f"void f_{a:08X}(Cpu*);" for a in order)
    rows = "\n".join(f"    {{0x{a:08X}u, f_{a:08X}}}," for a in order)
    save(folder / "table.c",
         f'#include "runtime/table.h"\n\n{declarations}\n\n'
         f"const TableEntry k_functions[] = {{\n{rows}\n}};\n"
         f"const unsigned k_function_count = {len(order)};\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("elf")
    parser.add_argument("output", type=pathlib.Path)
    parser.add_argument("--files", type=int, default=64)
    parser.add_argument("--frame-steps", type=pathlib.Path,
                        default=pathlib.Path(__file__).with_name("frame_steps.txt"))
    options = parser.parse_args()

    program = Program(options.elf)
    translator = Translator(program, read_frame_steps(options.frame_steps, program))
    write(program, translator, options.output, options.files)
    total = sum(size // 4 for _, size in program.functions.values())
    missing = sum(translator.missing.values())
    print(f"{len(program.functions)} functions, {total} instructions, {missing} not translated, "
          f"{translator.waits} loops that wait")
    for key, count in translator.missing.most_common():
        print("  ", *key, "x", count)


if __name__ == "__main__":
    main()
