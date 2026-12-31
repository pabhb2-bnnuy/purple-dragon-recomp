"""Works out which registers each function takes and gives back.

In the translated code registers are variables of each function, which the C compiler handles much
better than memory. What one function passes to another goes through `Cpu`, so we need to know what
that is. The console's compiler followed these rules, and we check that the program does too:

- r14 to r31, f14 to f31 and three sets of flags belong to each function: whoever uses them leaves
  them as they were. So they are never passed, and there is no need to save them.
- Anything else may be different after a call. The only ones worth passing are those that the other
  function reads (`needs`), or that someone reads after it ends (`gives`).

Sets of registers are numbers with one bit for each, which is quick to work with.
"""
import collections
import re

NAMES = ([f"r{i}" for i in range(32)] + [f"f{i}" for i in range(32)] + [f"g{i}" for i in range(32)]
         + [f"{flag}{i}" for i in range(8) for flag in ("lt", "gt", "eq", "un")]
         + ["ctr", "ca", "lr"])
BIT = {name: 1 << i for i, name in enumerate(NAMES)}
NAME = re.compile(r"\b(?:[rfg]\d+|(?:lt|gt|eq|un)\d|ctr|ca|lr)\b")
WRITE = re.compile(r"\s*(?:(--)(\w+)|(\w+)\s*=(?!=))")


def bits(names):
    total = 0
    for name in names:
        total |= BIT[name]
    return total


def names(total):
    found = []
    while total:
        low = total & -total
        found.append(NAMES[low.bit_length() - 1])
        total ^= low
    return found


STACK = BIT["r1"]
OWN = bits([f"{kind}{i}" for kind in "rfg" for i in range(14, 32)]
           + [f"{flag}{i}" for flag in ("lt", "gt", "eq", "un") for i in (2, 3, 4)])
# What can change in a call and still be read after it or in it. Comparisons are not, except the one
# that says whether there are decimals among the arguments of printf and the like.
SHARED = bits(["r0", "eq1", "ctr", "ca", "lr"] + [f"r{i}" for i in range(3, 13)]
              + [f"{kind}{i}" for kind in "fg" for i in range(14)])
FLAGS = bits([f"{flag}{i}" for flag in ("lt", "gt", "eq", "un") for i in range(8)])
# What a function may take if we cannot see which one it is, or if we may have our own.
ARGUMENTS = STACK | bits([f"r{i}" for i in range(3, 11)] + [f"f{i}" for i in range(1, 9)] + ["eq1"])
RESULTS = STACK | bits(["r3", "f1"])
SURE = bits(["r3", "r4", "f1"])  # numbers of 64 bits come back in two registers


class Reads(dict):
    """Which registers a piece of C reads before it writes them, and which it writes."""

    def __missing__(self, text):
        read = written = 0
        for part in re.split(r"[;{}]", text):
            targets = 0
            while (match := WRITE.match(part)) and (name := match[2] or match[3]) in BIT:
                targets |= BIT[name]
                if match[1]:
                    read |= BIT[name] & ~written
                part = part[match.end():]
            read |= bits(NAME.findall(part)) & ~written
            written |= targets
        self[text] = read, written
        return self[text]


reads = Reads()


class Function:
    """A function's steps, in blocks that always run whole."""

    def __init__(self, start, name, steps):
        self.start, self.name, self.steps = start, name, steps
        self.needs, self.gives = STACK, RESULTS
        # We have our own for many functions of the console's libraries, which have simple names.
        self.may_be_ours = not re.search(r"\w__(\d|Q\d|F)", name) or name.endswith("e")
        self.split()
        self.follow_writes()

    def split(self):
        starts, follow = {self.start}, {}
        for i, step in enumerate(self.steps):
            after = self.steps[i + 1].address if i + 1 < len(self.steps) else None
            jumps = {"go": [step.target], "switch": step.target}.get(step.action, [])
            if step.action in ("go", "switch", "return", "leave"):
                starts.update(jumps, [after] if after else [])
                follow[i] = list(jumps) + ([after] if step.test and after else [])
        self.blocks, self.next, order = [], [], {}
        for i, step in enumerate(self.steps):
            if step.address in starts:
                order[step.address] = len(self.blocks)
                self.blocks.append(range(i, i))
            self.blocks[-1] = range(self.blocks[-1].start, i + 1)
        for block in self.blocks:
            last = block[-1]
            after = [self.steps[last + 1].address] if last + 1 < len(self.steps) else []
            self.next.append([order[a] for a in follow.get(last, after)])
        self.labels = starts - {self.start} | {t for f in follow.values() for t in f}

    def follow_writes(self):
        """What may have happened to the registers before each step."""
        size = len(self.blocks)
        ever, since, lost = [0] * size, [0] * size, [0] * size
        # At each call or return: what `Cpu` does not know yet, and what may be left from another
        # call, so it cannot be an argument.
        self.changed, self.lost = {}, {}
        todo = list(range(size))
        while todo:
            block = todo.pop()
            e, s, l = ever[block], since[block], lost[block]
            for i in self.blocks[block]:
                step = self.steps[i]
                read, written = reads[step.text]
                if e & OWN & read != OWN & read and self.only_saves(step, read & OWN & ~e):
                    step.saves = True
                else:
                    step.saves = False
                e, s, l = e | written, s | written, l & ~written
                if step.action in ("call", "leave", "return"):
                    self.changed[i], self.lost[i] = s & (SHARED | STACK), l
                    if step.action == "call":
                        s = s | reads[step.instead][1] if step.test else 0
                        l = l | SHARED & ~SURE if step.test else SHARED & ~SURE
            for other in self.next[block]:
                if e & ~ever[other] or s & ~since[other] or l & ~lost[other]:
                    ever[other] |= e
                    since[other] |= s
                    lost[other] |= l
                    todo.append(other)
        for step in self.steps:
            if step.saves:
                step.text = step.rest = ""
                step.decimals = []

    @staticmethod
    def only_saves(step, unknown):
        """Whether it only stores registers that belong to whoever called this function."""
        parts = [part for part in step.text.split(";") if part.strip()]
        kept = bits(re.findall(r", ([rfg]\d+)\)", step.text))
        return kept == unknown and all(re.match(r" ?store", part) for part in parts)

    def live(self, transfer, seen=None):
        """Goes back through the code, and returns what the function reads that it did not write.

        `transfer` says what is read before a call or return, and `seen` gets what is read after
        each step. It may get several answers for a step; the last one is right.
        """
        size = len(self.blocks)
        start = [0] * size
        before = [[] for _ in range(size)]
        for block, following in enumerate(self.next):
            for other in following:
                before[other].append(block)
        todo = list(range(size))
        waiting = set(todo)
        while todo:
            block = todo.pop()
            waiting.discard(block)
            now = 0
            for other in self.next[block]:
                now |= start[other]
            for i in reversed(self.blocks[block]):
                step = self.steps[i]
                if step.action in ("call", "leave", "return"):
                    now = transfer(i, step, now) | (now if step.test else 0)
                read, written = reads[step.text]
                if step.action or step.test:
                    now |= bits(NAME.findall(step.test))
                    if isinstance(step.target, str):
                        now |= BIT[step.target]
                    elif step.action == "switch":
                        now |= BIT["ctr"]
                if seen:
                    seen(i, now)
                now = now & ~written | read
            if now != start[block]:
                start[block] = now
                for other in before[block]:
                    if other not in waiting:
                        waiting.add(other)
                        todo.append(other)
        return start[0]


class Passing:
    """What goes from each function of the program to the others."""

    def __init__(self, functions):
        self.functions = functions
        self.callers = collections.defaultdict(set)
        for f in functions.values():
            for step in f.steps:
                if step.action in ("call", "leave"):
                    self.callers[step.target].add(f.start)
        self.find_needs()
        self.find_gives()

    def needs(self, f, i):
        """What the function that step `i` calls reads."""
        other = self.functions.get(f.steps[i].target)
        needs = other.needs if other else STACK
        if not other or other.may_be_ours:
            needs |= ARGUMENTS
        return needs & ~f.lost[i]

    def find_needs(self):
        waiting = dict.fromkeys(self.functions)
        while waiting:
            start, _ = waiting.popitem()
            f = self.functions[start]

            def transfer(i, step, now):
                if step.action == "return":
                    return 0
                return (now & ~SHARED if step.action == "call" else 0) | self.needs(f, i)

            needs = f.live(transfer) & (SHARED | STACK) | f.needs
            if needs != f.needs:
                f.needs = needs
                waiting.update(dict.fromkeys(self.callers[start]))

    def find_gives(self):
        # Someone may call any function through a pointer, so they all give what those calls read.
        self.gives_any = RESULTS
        waiting = dict.fromkeys(self.functions)
        while waiting:
            start, _ = waiting.popitem()
            for target, wanted in self.wanted(self.functions[start]).items():
                if target in self.functions:
                    changed = [self.functions[target]]
                else:
                    if wanted & ~self.gives_any == 0:
                        continue
                    self.gives_any |= wanted
                    changed = self.functions.values()
                for f in changed:
                    if wanted & ~f.gives:
                        f.gives |= wanted
                        waiting[f.start] = None

    def wanted(self, f):
        """What it reads after calling each function."""
        found = collections.defaultdict(int)

        def transfer(i, step, now):
            if step.action != "return":
                later = f.gives & ~f.lost[i] if step.action == "leave" else now
                found[step.target] |= later & (SHARED | STACK)
            return self.at_call(f, i, step, now)

        f.live(transfer)
        return found

    def at_call(self, f, i, step, now):
        """What is read before a call or return if `now` is what is read after it.

        It includes what only passes through this function, from a call to the next.
        """
        kept = now & ~SHARED if step.action == "call" else 0
        return kept | self.given(f, i, now) & (SHARED | STACK)

    def given(self, f, i, now):
        """What a call or return passes on, if `now` is what is read after it."""
        if f.steps[i].action == "call":
            return self.needs(f, i) | now
        needs = self.needs(f, i) if f.steps[i].action == "leave" else 0
        return needs | f.gives & ~f.lost[i]
