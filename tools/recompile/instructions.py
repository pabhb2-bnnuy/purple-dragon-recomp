"""What each PowerPC instruction does, in C.

The processor's registers are variables of the C function: r0 to r31 for integers; f0 to f31 for
decimals, and g0 to g31 for the second number of each pair; lt0, gt0, eq0 and un0 for the result of
a comparison (there are eight sets); ctr, ca (the carry) and lr.

Decimals can also be kept in other ways, so what an instruction does with them is a `Decimal`:
decimals.py explains why. Loads and stores take an address and what to add to it, for addresses.py.
"""
import dataclasses

from decimals import Decimal
from program import signed

# The game's small variables are around these two addresses, which never change.
FIXED = {2: "_SDA2_BASE_", 13: "_SDA_BASE_"}
FLAGS = ("lt", "gt", "eq", "un")


@dataclasses.dataclass
class Step:
    """An instruction: some C, and then maybe a jump."""
    address: int
    text: str = ""          # all it does, in the plainest way
    decimals: list = dataclasses.field(default_factory=list)  # the part of it with decimals
    rest: str = ""          # and what comes after that
    test: str = ""          # the jump only happens if this is true
    action: str = ""        # "go", "call", "leave" (call and return), "return" or "switch"
    target: object = None   # an address, or the variable that has it
    instead: str = ""       # what happens if a call does not
    gathers: str = ""       # the variable that gets all the flags together

    def add(self, decimal, first=False):
        """Does something else with decimals, before or after the others."""
        self.decimals.insert(0 if first else len(self.decimals), decimal)
        self.text = " ".join([part.text for part in self.decimals] + [self.rest]).strip()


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
# The same for both numbers of a pair at once.
PAIR = {18: "_mm_div_ps({a}, {b})", 20: "_mm_sub_ps({a}, {b})", 21: "_mm_add_ps({a}, {b})",
        25: "_mm_mul_ps({a}, {c})", 24: "_mm_div_ps(both(1), {b})", 23: "choose({a}, {c}, {b})",
        28: "_mm_fmsub_ps({a}, {c}, {b})", 29: "_mm_fmadd_ps({a}, {c}, {b})",
        30: "negative(_mm_fmsub_ps({a}, {c}, {b}))", 31: "negative(_mm_fmadd_ps({a}, {c}, {b}))",
        10: "sum_first({a}, {b}, {c})", 11: "sum_second({a}, {b}, {c})",
        12: "_mm_mul_ps({a}, firsts({c}))", 13: "_mm_mul_ps({a}, seconds({c}))",
        14: "_mm_fmadd_ps({a}, firsts({c}), {b})", 15: "_mm_fmadd_ps({a}, seconds({c}), {b})"}
PAIR_MOVES = {72: "{b}", 40: "negative({b})", 264: "positive({b})", 136: "negative(positive({b}))"}
MERGES = {528: "firsts_of({a}, {b})", 560: "first_and_second({a}, {b})",
          592: "second_and_first({a}, {b})", 624: "seconds_of({a}, {b})"}
# Cache and ordering hints. They do nothing on PC.
NOTHING = {(31, x) for x in (598, 86, 54, 470, 982, 278, 246, 854)} | {(19, 150)}


def carry(target, total):
    return (f"{{ uint64_t t = {total}; ca = (uint32_t)(t >> 32); "
            f"{target} = (uint32_t)t; }}")


def with_floats(text):
    """The same C for floats instead of doubles."""
    return text.replace("fma(", "fmaf(").replace("fabs(", "fabsf(").replace("1.0 ", "1.0f ")


def place(base, offset, index=""):
    """Where to load or store: an address and what to add to it, maybe with another register."""
    if isinstance(base, int):
        return f"{base + offset & 0xFFFFFFFF:#x}u, 0"
    return f"{base}{index}, {offset:#x}"


def address_of(base, offset):
    """The C for an address. The base may be a number, if we already know it."""
    if isinstance(base, int):
        return f"{base + offset & 0xFFFFFFFF:#x}u"
    return f"{base} + {offset & 0xFFFFFFFF:#x}u" if offset else base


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
        does = self.plain(w, op, extended)
        if does is None:
            self.missing[(op, extended) if op in (4, 19, 31, 59, 63) else (op,)] += 1
            does = f'unsupported(c, 0x{address:08X}u, "{w:08X}");'
        if isinstance(does, str):
            return Step(address, does)
        decimal, rest = does if isinstance(does, tuple) else (does, "")
        step = Step(address, rest=rest)
        step.add(decimal)
        return step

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
        """What an instruction does: C, or a Decimal and maybe some C after it."""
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

        # Memory. Odd opcodes also change the base register.
        if op in (46, 47):
            do = "r{0} = load32({1});" if op == 46 else "store32({1}, r{0});"
            return " ".join(do.format(i, place(base, offset + 4 * (i - d))) for i in range(d, 32))
        if 32 <= op <= 55:
            after = f"{ra} = {ra} + {literal};" if op & 1 else ""
            return self.access(op & ~1, d, place(base, offset), after)
        if op in (56, 57, 60, 61):
            offset = signed(w & 0xFFF, 12)
            after = f"{ra} = {address_of(ra, offset)};" if op & 1 else ""
            return self.pair(op < 60, d, w >> 15 & 1, w >> 12 & 7,
                             lambda more: place(base, offset + more), after)
        if op == 31:
            return self.integer(w, extended, rd, ra, rb, a, b, d, record)
        if op in (4, 59, 63):
            return self.floating(w, op, extended, d, a, b)
        return None

    @staticmethod
    def access(op, d, where, after=""):
        if op in LOADS:
            return f"r{d} = {LOADS[op]}({where}); {after}".strip()
        if op in STORES:
            return f"{STORES[op]}({where}, r{d}); {after}".strip()
        load, store = f"loadf({where})", f"storef({where}, f{d});"
        return {48: Decimal("both", d, load, load),
                50: Decimal("first", d, f"loadd({where})", result="double"),
                52: Decimal("", d, store, store),
                54: Decimal("", d, f"stored({where}, f{d});")}[op], after

    @staticmethod
    def pair(load, d, one, kind, where, after):
        """Two decimals at once. Kind 0 is two floats; others are integers of some size."""
        if kind == 0:
            first, second = f"loadf({where(0)})", f"loadf({where(4)})"
            store, more = f"storef({where(0)}, f{d});", f" storef({where(4)}, g{d});"
            whole = f"load_pair({where(0)})", f"store_pair({where(0)}, p{d});"
        else:
            first, second = (f"load_scaled({where(0)}, {kind}, {i})" for i in (0, 1))
            store = f"store_scaled({where(0)}, {kind}, 0, f{d});"
            more = f" store_scaled({where(0)}, {kind}, 1, g{d});"
            whole = f"load_scaled_pair({where(0)}, {kind})", ""
        if load and one:
            return Decimal("pair", d, (first, "1.0"), pair=f"pair_of((float){first}, 1)"), after
        if load:
            return Decimal("pair", d, (first, second), pair=whole[0]), after
        if one:
            return Decimal("", d, store, store), after
        return Decimal("", d, store + more, pair=whole[1]), after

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
        where = place(base + rb, 0)
        moved = f"{ra} = {ra} + {rb};"
        if extended in INDEXED_LOADS:
            if extended in (55, 119, 311):
                return f"{moved} {rd} = {INDEXED_LOADS[extended]}({ra}, 0);"
            return f"{rd} = {INDEXED_LOADS[extended]}({where});"
        if extended in INDEXED_STORES:
            store = f"{INDEXED_STORES[extended]}({where}, {rd});"
            return f"{store} {moved}" if extended in (183, 247, 439) else store
        if extended in (535, 599, 663, 727):
            return self.access({535: 48, 599: 50, 663: 52, 727: 54}[extended], d, where)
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

        def pair(first, other, whole):
            return Decimal("pair", d, (f"(float)({first})", f"(float)({other})"),
                           pair=whole.format(a=f"p{a}", b=f"p{b}", c=f"p{k}"))

        def comparison(name):
            text = compare(d >> 2, f"{name}{a}", f"{name}{b}", True)
            return Decimal("", d, text, text, exact=text)

        if op == 4:
            if extended & 63 in (6, 7, 38, 39):
                base = f"r{a} + r{b}" if a else f"r{b}"
                after = f"r{a} = r{a} + r{b};" if extended & 32 else ""
                return self.pair(extended & 1 == 0, d, w >> 10 & 1, w >> 7 & 7,
                                 lambda more: place(base, more), after)
            if extended in MERGES:
                choice = extended - 528 >> 5
                return pair(f"{'fg'[choice >> 1]}{a}", f"{'fg'[choice & 1]}{b}", MERGES[extended])
            if extended in FLOAT_MOVES:
                return pair(*(lane(name, FLOAT_MOVES[extended]) for name in "fg"),
                            PAIR_MOVES[extended])
            if extended in (0, 32, 64, 96):
                return comparison("fg"[extended >> 6])
            if extended == 1014:
                return f"zero_block({f'r{a} + ' if a else ''}r{b}, 0);"
            if short in (12, 13, 14, 15):  # one number of the pair multiplies both
                factor = {"c": f"{'fg'[short & 1]}{k}"}
                return pair(*(lane(name, FLOAT[25 if short < 14 else 29], factor) for name in "fg"),
                            PAIR[short])
            if short == 10:
                return pair(f"f{a} + g{b}", f"g{k}", PAIR[short])
            if short == 11:
                return pair(f"f{k}", f"f{a} + g{b}", PAIR[short])
            if short in FLOAT:
                return pair(*(lane(name, FLOAT[short]) for name in "fg"), PAIR.get(short, ""))
            return None

        if op == 59:
            if short in FLOAT:
                text = lane("f", FLOAT[short])
                return Decimal("both", d, f"(float)({text})", f"(float)({with_floats(text)})")
            return None
        if extended in (0, 32):
            return comparison("f")
        if extended in FLOAT_MOVES:
            text = lane("f", FLOAT_MOVES[extended])
            return Decimal("first", d, text, with_floats(text), result="same")
        if extended == 12:
            return Decimal("both", d, f"(float)f{b}", f"f{b}")
        if extended in (14, 15):
            text = f"to_integer({f'f{b}' if extended == 15 else f'rint(f{b})'})"
            return Decimal("first", d, text, result="double")
        if extended == 583:
            return Decimal("first", d, "double_of_bits(c->fpscr)", result="double")
        if extended == 711:
            return Decimal("", d, f"c->fpscr = (uint32_t)bits_of_double(f{b});")
        if extended in (38, 70):
            verb = "|=" if extended == 38 else "&= ~"
            return f"c->fpscr {verb} {0x80000000 >> d:#x}u;"
        if short in FLOAT:
            text = lane("f", FLOAT[short])
            if short == 23:
                return Decimal("first", d, text, text, result="same", exact=f"f{a}")
            return Decimal("first", d, text, result="double")
        return None
