"""Chooses how to keep the decimals of each function.

A register of the console holds two decimals of 64 bits, but nearly everything is done with 32. A PC
does it fastest with a variable for each way of using them, so register 1 may be in:

- `s1`: its first number, as a float.
- `p1`: both, as a pair of floats that the PC adds or multiplies at once.
- `f1` and `g1`: each of them as a double, which can hold anything.

First we go forward to find which numbers are surely floats, and then back to find which of those
variables somebody will read. Each instruction writes only those.
"""
import dataclasses
import re

LANE = re.compile(r"\b([fg])(\d+)\b")
PAIR = re.compile(r"\bp(\d+)\b")
ALL = (1 << 32) - 1
PASSED = (1 << 14) - 1  # the registers that a call may change


@dataclasses.dataclass
class Decimal:
    """Something that an instruction does with decimals.

    Its C has the registers' names as in the text of a step: f1 and g1 for the two numbers.
    """
    into: str              # "both" gets the same number twice; "pair", "first" or "" (nothing)
    register: int
    double: object         # the C with doubles; for a pair, two of them
    single: str = ""       # the C with floats, if they are enough
    pair: str = ""         # the C that does both at once, with p1 and so on
    result: str = "float"  # or "double", "same" as what it reads, or "given" (see Known)
    exact: str = ""        # what has to be surely a float to use floats
    lanes: list = dataclasses.field(init=False)

    def __post_init__(self):
        text = self.double if isinstance(self.double, str) else " ".join(self.double)
        self.lanes = [(kind, int(number)) for kind, number in set(LANE.findall(text))]
        self.pairs = {int(number) for number in PAIR.findall(self.pair)}
        self.exact = {(kind, int(number)) for kind, number in LANE.findall(self.exact)}

    @property
    def text(self):
        """The plain way, with doubles. The analysis of registers.py reads this."""
        d = self.register
        if self.into == "both":
            return f"f{d} = g{d} = {self.double};"
        if self.into == "first":
            return f"f{d} = {self.double};"
        if self.into == "pair":
            return f"{{ double x = {self.double[0]}, y = {self.double[1]}; f{d} = x; g{d} = y; }}"
        return self.double


class Known:
    """What we know of each number at some point of a function, with one bit for each register.

    `float` are surely floats. `given` also has those that come from another function: if an
    instruction for floats reads them, then they are.
    """
    __slots__ = ("float", "given")

    def __init__(self, floats=(0, 0), given=(ALL, ALL)):
        self.float, self.given = list(floats), list(given)

    def copy(self):
        return Known(self.float, self.given)

    def meet(self, other):
        """Keeps only what both know. Returns whether anything changed."""
        changed = False
        for mine, theirs in ((self.float, other.float), (self.given, other.given)):
            for lane in (0, 1):
                if mine[lane] & ~theirs[lane]:
                    mine[lane] &= theirs[lane]
                    changed = True
        return changed

    def is_float(self, lane):
        second = lane[0] == "g"
        return self.float[second] >> lane[1] & 1 and (not second or self.both_given(lane[1]))

    def is_given(self, lane):
        return self.both_given(lane[1]) if lane[0] == "g" else self.given[0] >> lane[1] & 1

    def both_given(self, register):
        """The second number of a register is only kept as a float together with the first."""
        return self.given[0] & self.given[1] & 1 << register

    def set(self, lane, register, floats, given):
        bit = 1 << register
        self.float[lane] = self.float[lane] | bit if floats else self.float[lane] & ~bit
        self.given[lane] = self.given[lane] | bit if given else self.given[lane] & ~bit

    def after_call(self, sometimes):
        self.float = [mine & ~PASSED for mine in self.float]
        if not sometimes:
            self.given = [mine | PASSED for mine in self.given]


def variable(kind, register):
    """The bit of a variable in a set of them."""
    return 1 << "spfg".index(kind) * 32 + register


def exactly(lane, known, cast="(double)"):
    """The C for a number, and the variable it is in."""
    kind, register = lane
    if not known.is_float(lane):
        return f"{kind}{register}", variable(kind, register)
    return as_float(lane, cast)


def as_float(lane, cast=""):
    kind, register = lane
    if kind == "f":
        return f"{cast}s{register}", variable("s", register)
    return f"{cast}second(p{register})", variable("p", register)


class Way:
    """How to write a Decimal, once we know what its numbers are."""

    def __init__(self, decimal, known):
        self.decimal = d = decimal
        self.pair = self.single = self.double = None
        floats = all(known.is_given(lane) for lane in d.lanes)
        floats = floats and all(known.is_float(lane) for lane in d.exact)
        if d.pair and all(known.both_given(register) for register in d.pairs):
            self.pair = d.pair, sum(variable("p", register) for register in d.pairs)
        elif d.single and floats:
            self.single = self.fill(d.single, d.lanes, as_float)
        if d.result == "same" or not self.pair and not self.single:
            parts = [d.double] if isinstance(d.double, str) else d.double
            filled = [self.fill(part, d.lanes, lambda lane: exactly(lane, known)) for part in parts]
            uses = 0
            for _, used in filled:
                uses |= used
            self.double = [text for text, _ in filled], uses
        self.learn(known, floats)

    @staticmethod
    def fill(text, lanes, write):
        uses = 0
        written = {}
        for lane in lanes:
            name, used = write(lane)
            if re.search(rf"\b{lane[0]}{lane[1]}\b", text):
                written[f"{lane[0]}{lane[1]}"] = name
                uses |= used
        return LANE.sub(lambda match: written[match[0]], text), uses

    def learn(self, known, floats):
        """What is known after it."""
        d = self.decimal
        if not d.into:
            return
        surely, maybe = d.result == "float", d.result in ("float", "given")
        if d.result == "same":
            surely = all(known.is_float(lane) for lane in d.lanes)
            maybe = floats
        known.set(0, d.register, surely, maybe)
        if d.into != "first":
            known.set(1, d.register, surely, maybe)

    def writes(self):
        """The variables that it gives a value to, so nobody needs what they had."""
        d = self.decimal
        if not d.into:
            return 0
        kinds = "sf" if d.into == "first" else "spfg"
        return sum(variable(kind, d.register) for kind in kinds)

    def reads(self, later):
        """The variables that it reads, if `later` are those that somebody reads after it."""
        d = self.decimal
        if not d.into:
            return (self.pair or self.single or self.double)[1]
        wanted = {kind for kind in "spfg" if later & variable(kind, d.register)}
        if d.into == "first":
            wanted.discard("g")
            uses = 0
            if "f" in wanted:
                uses |= (self.double or self.single)[1]
            if wanted & {"s", "p"}:
                uses |= self.single[1]
            return uses  # what it does not change of p is already in `later`
        return (self.pair or self.single or self.double)[1] if wanted else 0

    def write(self, later):
        """The C, only for the variables that somebody reads after it."""
        d = self.decimal
        n = d.register
        if not d.into:
            return self.pair[0] if self.pair else self.single[0] if self.single else self.double[0][0]
        wanted = [kind for kind in "spfg" if later & variable(kind, n)]
        if d.into == "first":
            return self.write_first(wanted, n)
        if not wanted:
            return ""
        if self.pair:
            from_pair = {"s": f"s{n} = first(p{n});", "f": f"f{n} = first(p{n});",
                         "g": f"g{n} = second(p{n});", "p": ""}
            if wanted == ["s"]:
                return f"s{n} = first({self.pair[0]});"
            return " ".join([f"p{n} = {self.pair[0]};"] + [from_pair[k] for k in wanted if k != "p"])
        if d.into == "pair":
            x, y = self.double[0]
            ways = {"s": f"s{n} = (float)x;", "p": f"p{n} = pair_of((float)x, (float)y);",
                    "f": f"f{n} = x;", "g": f"g{n} = y;"}
            return f"{{ double x = {x}, y = {y}; {' '.join(ways[kind] for kind in wanted)} }}"
        value = self.single[0] if self.single else self.double[0][0]
        base = "f" if d.result == "given" else "s"
        ways = {"s": "s{n} = (float){v};", "p": "p{n} = both((float){v});", "f": "f{n} = {v};",
                "g": "g{n} = {v};"}
        if base == "s":
            ways["s"], ways["p"] = "s{n} = {v};", "p{n} = both({v});"
        if len(wanted) == 1:
            return ways[wanted[0]].format(n=n, v=value if base == "s" else f"({value})")
        first = f"{base}{n} = {value};"
        return " ".join([first] + [ways[k].format(n=n, v=f"{base}{n}") for k in wanted if k != base])

    def write_first(self, wanted, n):
        lines = []
        if "f" in wanted:
            lines.append(f"f{n} = {self.double[0][0] if self.double else self.single[0]};")
        if "p" in wanted:
            lines.append(f"p{n} = with_first(p{n}, {self.single[0]});")
        if "s" in wanted:
            lines.append(f"s{n} = {self.single[0]};")
        return " ".join(lines)


class Kept:
    """The variables of a function's decimals. `given` says what each call or return passes on."""

    def __init__(self, function, given):
        self.function = function
        self.ways, self.passed = {}, {}
        self.follow(given)
        self.go_back()

    def follow(self, given):
        f = self.function
        before = [None] * len(f.blocks)
        before[0] = Known()
        todo = [0]
        while todo:
            block = todo.pop()
            known = before[block].copy()
            for i in f.blocks[block]:
                step = f.steps[i]
                if step.decimals:
                    self.ways[i] = [Way(decimal, known) for decimal in step.decimals]
                if step.action in ("call", "leave", "return"):
                    self.passed[i] = [(name, exactly((name[0], int(name[1:])), known, ""))
                                      for name in given.get(i, ()) if LANE.fullmatch(name)]
                    known.after_call(bool(step.test))
            for other in f.next[block]:
                if before[other] is None:
                    before[other] = known.copy()
                    todo.append(other)
                elif before[other].meet(known):
                    todo.append(other)

    def go_back(self):
        f = self.function
        size = len(f.blocks)
        start = [0] * size
        before = [[] for _ in range(size)]
        for block, following in enumerate(f.next):
            for other in following:
                before[other].append(block)
        self.later, self.after_call = {}, {}
        kept = ~sum(PASSED << 32 * i for i in range(4))
        todo = list(range(size))
        while todo:
            block = todo.pop()
            now = 0
            for other in f.next[block]:
                now |= start[other]
            for i in reversed(f.blocks[block]):
                step = f.steps[i]
                if step.action in ("call", "leave", "return"):
                    self.after_call[i] = now
                    always = now & kept if step.action == "call" else 0
                    now = always | (now if step.test else 0)
                    for _, (_, used) in self.passed.get(i, ()):
                        now |= used
                ways = self.ways.get(i, ())
                if ways:
                    self.later[i] = []
                for way in reversed(ways):
                    self.later[i].insert(0, now)
                    now = now & ~way.writes() | way.reads(now)
            if now & ~start[block]:
                start[block] |= now
                todo.extend(before[block])
        self.taken = start[0]

    def write(self, i):
        """The C for what a step does with decimals."""
        ways = zip(self.ways.get(i, ()), self.later.get(i, ()))
        return " ".join(text for way, later in ways if (text := way.write(later)))

    def give(self, i):
        """Passes numbers on before a call or return."""
        return [f"c->f[{name[1:]}][{'fg'.index(name[0])}] = {text};"
                for name, (text, _) in self.passed.get(i, ())]

    def take(self, i):
        """Takes them back after a call."""
        now = self.after_call[i]
        return [f"{name} = {value};" for name, value in self.values(now)
                if 1 << int(name[1:]) & PASSED]

    def first_values(self, kind):
        """The variables of a kind that have a value when the function starts."""
        return {name: value for name, value in self.values(self.taken) if name[0] == kind}

    @staticmethod
    def values(variables):
        ways = {"s": "(float)c->f[{0}][0]", "p": "pair_from(c->f[{0}])", "f": "c->f[{0}][0]",
                "g": "c->f[{0}][1]"}
        while variables:
            low = variables & -variables
            variables ^= low
            kind, register = divmod(low.bit_length() - 1, 32)
            yield f"{'spfg'[kind]}{register}", ways["spfg"[kind]].format(register)
