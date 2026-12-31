"""What each PowerPC instruction does, in C.

The processor's registers are variables of the C function: r0 to r31 for integers; f0 to f31 for
decimals, and g0 to g31 for the second number of each pair; lt0, gt0, eq0 and un0 for the result of
a comparison (there are eight sets); ctr, ca (the carry) and lr.
"""
import dataclasses

from program import signed

# The game's small variables are around these two addresses, which never change.
FIXED = {2: "_SDA2_BASE_", 13: "_SDA_BASE_"}
FLAGS = ("lt", "gt", "eq", "un")


@dataclasses.dataclass
class Step:
    """An instruction: some C, and then maybe a jump."""
    address: int
    text: str = ""
    test: str = ""          # the jump only happens if this is true
    action: str = ""        # "go", "call", "leave" (call and return), "return" or "switch"
    target: object = None   # an address, or the variable that has it
    instead: str = ""       # what happens if a call does not
    gathers: str = ""       # the variable that gets all the flags together


def flag(bit):
    return f"{FLAGS[bit & 3]}{bit >> 2}"


def gather_flags(target, known):
    """All the flags in a number. Only those that the function has set can matter."""
    fields = [f"(uint32_t){flag(bit)} << {31 - bit}" for bit in range(32) if flag(bit) in known]
    return f"{target} = {' | '.join(fields) or '0'};"


def mask(begin, end):
    left, right = 0xFFFFFFFF >> begin, 0xFFFFFFFF << (31 - end) & 0xFFFFFFFF
    return left & right if begin <= end else left | right


def compare(field, a, b, floats=False):
    """The variables that say how two numbers compare."""
    unordered = f"{a} != {a} || {b} != {b}" if floats else "0"
    return (f"lt{field} = {a} < {b}; gt{field} = {a} > {b}; eq{field} = {a} == {b}; "
            f"un{field} = {unordered};")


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
         536: "({b} & 63) > 31 ? 0 : {s} >> ({b} & 31)"}
# rD = f(rA, rB)
ARITHMETIC = {266: "{a} + {b}", 40: "{b} - {a}", 235: "{a} * {b}", 104: "0u - {a}",
              75: "(uint32_t)((int64_t)(int32_t){a} * (int32_t){b} >> 32)",
              11: "(uint32_t)((uint64_t){a} * {b} >> 32)",
              491: "divide_signed({a}, {b})", 459: "{b} ? {a} / {b} : 0"}
# rD = one number + another + one more, keeping what does not fit in 32 bits as the carry.
CARRYING = {10: "{a} + (uint64_t){b}", 8: "({a} ^ 0xFFFFFFFFu) + (uint64_t){b} + 1",
            138: "{a} + (uint64_t){b} + ca", 136: "({a} ^ 0xFFFFFFFFu) + (uint64_t){b} + ca",
            202: "{a} + (uint64_t)ca", 200: "({a} ^ 0xFFFFFFFFu) + (uint64_t)ca",
            234: "{a} + (uint64_t)0xFFFFFFFFu + ca"}
# Shared by the single, double and paired forms. fma() rounds once, like the console.
FLOAT = {18: "{a} / {b}", 20: "{a} - {b}", 21: "{a} + {b}", 25: "{a} * {c}",
         24: "1.0 / {b}", 26: "reciprocal_root({b})", 23: "{a} >= 0 ? {c} : {b}",
         28: "fma({a}, {c}, -{b})", 29: "fma({a}, {c}, {b})",
         30: "-fma({a}, {c}, -{b})", 31: "-fma({a}, {c}, {b})"}
FLOAT_MOVES = {72: "{b}", 40: "-{b}", 264: "fabs({b})", 136: "-fabs({b})"}
# Cache and ordering hints. They do nothing on PC.
NOTHING = {(31, x) for x in (598, 86, 54, 470, 982, 278, 246, 854)} | {(19, 150)}


def carry(target, total):
    return (f"{{ uint64_t t = {total}; ca = (uint32_t)(t >> 32); "
            f"{target} = (uint32_t)t; }}")


def address_of(base, offset):
    """The C for an address. The base may be a number, if we already know it."""
    if isinstance(base, int):
        return f"{(base + offset) & 0xFFFFFFFF:#x}u"
    if offset == 0:
        return base
    return f"{base} + {offset & 0xFFFFFFFF:#x}u"


class Reader:
    """Turns instructions into steps. Those it does not know are counted in `missing`."""

    def __init__(self, program, missing):
        self.missing = missing
        self.fixed = {number: program.symbols[name] for number, name in FIXED.items()}
        self.code_pointers = program.code_pointers

    def read(self, address, w, start, end):
        op, extended = w >> 26, w >> 1 & 0x3FF
        if (op, extended) in NOTHING or w == 0x60000000:
            return Step(address)
        if op in (16, 18) or op == 19 and extended in (16, 528):
            return self.branch(address, w, start, end)
        if (op, extended) == (31, 19):
            return Step(address, gathers=f"r{w >> 21 & 31}")
        text = self.plain(w, op, extended)
        if text is None:
            self.missing[(op, extended) if op in (4, 19, 31, 59, 63) else (op,)] += 1
            text = f'unsupported(c, 0x{address:08X}u, "{w:08X}");'
        return Step(address, text)

    def branch(self, address, w, start, end):
        op, extended, link = w >> 26, w >> 1 & 0x3FF, w & 1
        step = Step(address)
        if op == 18:
            target = signed(w & 0x3FFFFFC, 26) + (0 if w & 2 else address)
        else:
            options, bit = w >> 21 & 31, w >> 16 & 31
            tests = []
            if not options & 4:
                step.text = "--ctr;"
                tests.append(f"ctr {'==' if options & 2 else '!='} 0")
            if not options & 16:
                tests.append(f"{'' if options & 8 else '!'}{flag(bit)}")
            step.test = " && ".join(tests)
            target = signed(w & 0xFFFC, 16) + (0 if w & 2 else address)
        if op == 19:
            step.target = "lr" if extended == 16 else "ctr"
            step.action = "call" if link else "return" if extended == 16 else "switch"
            if step.action == "switch":
                step.target = [t for t in range(start + 4, end, 4) if t in self.code_pointers]
                if not step.target:
                    step.action, step.target = "leave", "ctr"
            return step
        step.target = target & 0xFFFFFFFF
        step.action = "call" if link else "go" if start <= step.target < end else "leave"
        return step

    def plain(self, w, op, extended):
        d, a, b = w >> 21 & 31, w >> 16 & 31, w >> 11 & 31
        unsigned, offset = w & 0xFFFF, signed(w & 0xFFFF, 16)
        rd, ra, rb = f"r{d}", f"r{a}", f"r{b}"
        base = 0 if a == 0 else self.fixed.get(a, ra)
        literal = f"{offset & 0xFFFFFFFF:#x}u"
        record = " " + compare(0, "(int32_t){0}", "0") if w & 1 else ""

        if op == 19:
            logic = {193: "{x} ^ {y}", 449: "{x} | {y}", 257: "{x} & {y}", 289: "!({x} ^ {y})",
                     33: "!({x} | {y})", 129: "{x} & !{y}", 417: "{x} | !{y}", 225: "!({x} & {y})"}
            if extended in logic:
                # Something with itself only sets the flag: say so, so that it reads nothing.
                if a == b and extended in (193, 289):
                    return f"{flag(d)} = {int(extended == 289)};"
                return f"{flag(d)} = {logic[extended].format(x=flag(a), y=flag(b))};"
            if extended == 0:
                return " ".join(f"{name}{d >> 2} = {name}{a >> 2};" for name in FLAGS)
            return None

        # Integers with a constant
        simple = {14: lambda: f"{rd} = {address_of(base, offset)};",
                  15: lambda: f"{rd} = {address_of(base, unsigned << 16)};",
                  7: lambda: f"{rd} = {ra} * {literal};",
                  8: lambda: carry(rd, f"({ra} ^ 0xFFFFFFFFu) + (uint64_t){literal} + 1"),
                  12: lambda: carry(rd, f"{ra} + (uint64_t){literal}"),
                  13: lambda: carry(rd, f"{ra} + (uint64_t){literal}") + " "
                      + compare(0, f"(int32_t){rd}", "0"),
                  10: lambda: compare(d >> 2, ra, f"{unsigned:#x}u"),
                  11: lambda: compare(d >> 2, f"(int32_t){ra}", str(offset)),
                  24: lambda: f"{ra} = {rd} | {unsigned:#x}u;",
                  25: lambda: f"{ra} = {rd} | {unsigned << 16:#x}u;",
                  26: lambda: f"{ra} = {rd} ^ {unsigned:#x}u;",
                  27: lambda: f"{ra} = {rd} ^ {unsigned << 16:#x}u;",
                  28: lambda: f"{ra} = {rd} & {unsigned:#x}u; " + compare(0, f"(int32_t){ra}", "0"),
                  29: lambda: f"{ra} = {rd} & {unsigned << 16:#x}u; "
                      + compare(0, f"(int32_t){ra}", "0")}
        if op in simple:
            return simple[op]()
        if op in (20, 21, 23):
            m = mask(w >> 6 & 31, w >> 1 & 31)
            turned = rd if op == 21 and b == 0 else f"rotate({rd}, {rb if op == 23 else b})"
            value = f"{turned} & {m:#x}u"
            if op == 20:
                value = f"({value}) | ({ra} & {m ^ 0xFFFFFFFF:#x}u)"
            return f"{ra} = {value};" + record.format(ra)

        # Memory. Odd opcodes also update the base register. The stack and the game's small
        # variables are always in main memory, so there is no need to check.
        near = "near_" if a in (1, 2, 13) else ""
        if op in (46, 47):
            do = "r{0} = {1}load32({2});" if op == 46 else "{1}store32({2}, r{0});"
            return " ".join(do.format(i, near, address_of(base, offset + 4 * (i - d)))
                            for i in range(d, 32))
        if 32 <= op <= 55:
            update = op & 1
            where = "ea" if update else address_of(base, offset)
            text = self.access(op & ~1, d, near, where)
            return f"{{ uint32_t ea = {ra} + {literal}; {text} {ra} = ea; }}" if update else text
        if op in (56, 57, 60, 61):
            return self.pair(op < 60, d, w >> 15 & 1, w >> 12 & 7, near, a,
                             address_of(base, signed(w & 0xFFF, 12)), op & 1)
        if op == 31:
            return self.integer(w, extended, rd, ra, rb, a, b, d, record)
        if op in (4, 59, 63):
            return self.floating(w, op, extended, d, a, b)
        return None

    @staticmethod
    def access(op, d, near, where):
        if op in LOADS:
            verb = LOADS[op].replace("load", near + "load")
            return f"r{d} = {verb}({where});"
        if op in STORES:
            return f"{near}{STORES[op]}({where}, r{d});"
        return {48: f"f{d} = g{d} = {near}loadf({where});", 50: f"f{d} = {near}loadd({where});",
                52: f"{near}storef({where}, f{d});", 54: f"{near}stored({where}, f{d});"}[op]

    @staticmethod
    def pair(load, d, one, kind, near, a, where, update):
        """Two decimals at once. Kind 0 is two floats; the others are looked up as we go."""
        before, after = "", ""
        if update:
            before, after, where = f"{{ uint32_t ea = {where}; ", f" r{a} = ea; }}", "ea"
        if kind == 0 and load:
            second = "1.0" if one else f"{near}loadf({where} + 4)"
            text = f"f{d} = {near}loadf({where}); g{d} = {second};"
        elif kind == 0:
            second = "" if one else f" {near}storef({where} + 4, g{d});"
            text = f"{near}storef({where}, f{d});{second}"
        elif load:
            second = "1.0" if one else f"load_scaled({where}, {kind}, 1)"
            text = f"f{d} = load_scaled({where}, {kind}, 0); g{d} = {second};"
        else:
            second = "" if one else f" store_scaled({where}, {kind}, 1, g{d});"
            text = f"store_scaled({where}, {kind}, 0, f{d});{second}"
        return before + text + after

    def integer(self, w, extended, rd, ra, rb, a, b, d, record):
        base = f"{ra} + " if a else ""
        if extended == 444 and d == b:
            return f"{ra} = {rd};" + record.format(ra)
        if extended in LOGIC:
            return f"{ra} = {LOGIC[extended].format(s=rd, b=rb)};" + record.format(ra)
        if extended in (824, 792):
            count = b if extended == 824 else f"({rb} & 63)"
            return (f"ca = lost_when_shifted({rd}, {count}); "
                    f"{ra} = shift_right_signed({rd}, {count});" + record.format(ra))
        if extended in ARITHMETIC:
            return f"{rd} = {ARITHMETIC[extended].format(a=ra, b=rb)};" + record.format(rd)
        if extended in CARRYING:
            return carry(rd, CARRYING[extended].format(a=ra, b=rb)) + record.format(rd)
        if extended == 0:
            return compare(d >> 2, f"(int32_t){ra}", f"(int32_t){rb}")
        if extended == 32:
            return compare(d >> 2, ra, rb)
        update = extended in (55, 119, 311, 183, 247, 439)
        where, before, after = f"{base}{rb}", "", ""
        if update:
            before, after, where = f"{{ uint32_t ea = {where}; ", f" {ra} = ea; }}", "ea"
        if extended in INDEXED_LOADS:
            return f"{before}{rd} = {INDEXED_LOADS[extended]}({where});{after}"
        if extended in INDEXED_STORES:
            return f"{before}{INDEXED_STORES[extended]}({where}, {rd});{after}"
        if extended in (535, 599, 663, 727):
            return self.access({535: 48, 599: 50, 663: 52, 727: 54}[extended], d, "", where)
        if extended == 1014:
            return f"zero_block({where});"
        if extended == 144:
            return " ".join(f"{flag(4 * i + j)} = {rd} >> {31 - 4 * i - j} & 1;"
                            for i in range(8) if w >> 12 & 0x80 >> i for j in range(4))
        if extended in (339, 467):
            number = (w >> 16 & 31) | (w >> 11 & 31) << 5
            if number == 1:
                return f"{rd} = ca << 29;" if extended == 339 else f"ca = {rd} >> 29 & 1;"
            name = {8: "lr", 9: "ctr"}.get(number, f"c->spr[{number}]")
            if 912 <= number < 920:
                name = f"c->gqr[{number - 912}]"
            return f"{rd} = {name};" if extended == 339 else f"{name} = {rd};"
        return None

    def floating(self, w, op, extended, d, a, b):
        k, short = w >> 6 & 31, extended & 31

        def lane(name, template, second=None):
            fields = {"a": f"{name}{a}", "b": f"{name}{b}", "c": f"{name}{k}"}
            fields.update(second or {})
            return template.format(**fields)

        def pair(first, other):
            return (f"{{ double x = (float)({first}), y = (float)({other}); "
                    f"f{d} = x; g{d} = y; }}")

        if op == 4:
            if extended & 63 in (6, 7, 38, 39):
                where = f"r{a} + r{b}" if a else f"r{b}"
                return self.pair(extended & 1 == 0, d, w >> 10 & 1, w >> 7 & 7, "", a, where,
                                 extended & 32)
            if extended in (528, 560, 592, 624):
                choice = extended - 528 >> 5
                return pair(f"{'fg'[choice >> 1]}{a}", f"{'fg'[choice & 1]}{b}")
            if extended in FLOAT_MOVES:
                return pair(*(lane(name, FLOAT_MOVES[extended]) for name in "fg"))
            if extended in (0, 32, 64, 96):
                name = "fg"[extended >> 6]
                return compare(d >> 2, f"{name}{a}", f"{name}{b}", True)
            if extended == 1014:
                return f"zero_block({f'r{a} + ' if a else ''}r{b});"
            if short in (12, 13, 14, 15):  # one number of the pair multiplies both
                factor = {"c": f"{'fg'[short & 1]}{k}"}
                return pair(*(lane(name, FLOAT[25 if short < 14 else 29], factor) for name in "fg"))
            if short == 10:
                return pair(f"f{a} + g{b}", f"g{k}")
            if short == 11:
                return pair(f"f{k}", f"f{a} + g{b}")
            if short in FLOAT:
                return pair(*(lane(name, FLOAT[short]) for name in "fg"))
            return None

        if op == 59:
            if short in FLOAT:
                return f"f{d} = g{d} = (float)({lane('f', FLOAT[short])});"
            return None
        if extended in (0, 32):
            return compare(d >> 2, f"f{a}", f"f{b}", True)
        if extended in FLOAT_MOVES:
            return f"f{d} = {lane('f', FLOAT_MOVES[extended])};"
        if extended == 12:
            return f"f{d} = g{d} = (float)f{b};"
        if extended in (14, 15):
            return f"f{d} = to_integer({f'f{b}' if extended == 15 else f'rint(f{b})'});"
        if extended == 583:
            return f"f{d} = double_of_bits(c->fpscr);"
        if extended == 711:
            return f"c->fpscr = (uint32_t)bits_of_double(f{b});"
        if extended in (38, 70):
            verb = "|=" if extended == 38 else "&= ~"
            return f"c->fpscr {verb} {0x80000000 >> d:#x}u;"
        if short in FLOAT:
            return f"f{d} = {lane('f', FLOAT[short])};"
        return None
