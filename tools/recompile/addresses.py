"""Finds out where the addresses that each function uses lead, to reach them as fast as possible.

A load or store by the game may go to main memory, to the graphics queue or to the hardware, and
finding out takes longer than doing it. But most of the time we can know before:

- The stack and the game's small variables are always in main memory.
- The graphics queue is written through an address that is in the code.
- Only the console's libraries use the hardware. So in the rest of the program, after using an
  address once, whatever is near it is in memory too.

The C for a load or store says which one it is: `near_load32` does not look at the address,
`check_load32` stops the game if it is wrong, `queue32` goes to the graphics queue, and `load32`
finds out.
"""
import re

ACCESS = re.compile(r"\b((?:load|store)\w+|zero_block)\((0x[0-9a-f]+u|r\d+)(?: \+ (r\d+))?, (-?0x[0-9a-f]+|0)")
SET = re.compile(r"\s*(r\d+) = (.*)")
CONSTANT = re.compile(r"(0x[0-9a-f]+)u")
SUM = re.compile(r"(r\d+)(?: ([+|]) (?:(r\d+)|(0x[0-9a-f]+)u))?")
GAME = re.compile(r"[\w>]__(\d|Q\d|F)")  # the authors' code is C++, and the libraries are C
START, END = 0x80000000, 0x81800000
QUEUE = 0xCC008000
LOST = {f"r{i}" for i in (0, *range(3, 13))}  # what a call may change


class Actions(dict):
    """The registers that a piece of C uses as addresses, and what it gives to them."""

    def __missing__(self, text):
        actions = []
        for part in text.split(";"):
            for match in ACCESS.finditer(part):
                actions.append(("use", match[2], match[3]))
            if match := SET.fullmatch(part):
                target, value = match.groups()
                if number := CONSTANT.fullmatch(value):
                    actions.append(("number", target, int(number[1], 16)))
                elif parts := SUM.fullmatch(value):
                    more = int(parts[4], 16) if parts[4] else 0
                    actions.append((parts[2] or "+", target, parts[1], parts[3], more))
                else:
                    actions.append(("lose", target))
        self[text] = actions
        return actions


actions = Actions()


class Point:
    """What is known at some point: which registers lead to memory, and which have a known number."""

    def __init__(self, sure=("r1",), numbers=()):
        self.sure, self.numbers = set(sure), dict(numbers)

    def copy(self):
        return Point(self.sure, self.numbers)

    def meet(self, other):
        sure = self.sure & other.sure
        numbers = {name: value for name, value in self.numbers.items()
                   if other.numbers.get(name) == value}
        changed = len(sure) < len(self.sure) or len(numbers) < len(self.numbers)
        self.sure, self.numbers = sure, numbers
        return changed

    def lose(self, name):
        self.sure.discard(name)
        self.numbers.pop(name, None)

    def number(self, name):
        if name and name.startswith("0x"):
            return int(name[:-1], 16)
        return self.numbers.get(name)

    def is_sure(self, name):
        if name in self.sure:
            return True
        number = self.number(name)
        return number is not None and START <= number < END

    def follow(self, text, is_game):
        for action in actions[text]:
            if action[0] == "use":
                _, base, index = action
                if is_game and not index and self.number(base) is None:
                    self.sure.add(base)
            elif action[0] == "lose":
                self.lose(action[1])
            elif action[0] == "number":
                self.lose(action[1])
                self.numbers[action[1]] = action[2]
            else:
                self.add(*action)

    def add(self, sign, target, one, other, more):
        value = self.number(one)
        sure = one in self.sure
        if other:
            second = self.number(other)
            sure = self.is_sure(one) or self.is_sure(other)
            value = None if value is None or second is None else value + second
        elif value is not None:
            value = value | more if sign == "|" else value + more
        elif sign == "|" or 0x01000000 < more < 0xFF000000:
            sure = False
        self.lose(target)
        if value is not None:
            self.numbers[target] = value & 0xFFFFFFFF
        elif sure:
            self.sure.add(target)


class Addresses:
    def __init__(self, function):
        self.is_game = bool(GAME.search(function.name))
        self.points = {}
        blocks = function.blocks
        before = [None] * len(blocks)
        before[0] = Point()
        todo = [0]
        while todo:
            block = todo.pop()
            point = before[block].copy()
            for i in blocks[block]:
                step = function.steps[i]
                self.points[i] = point.copy()
                point.follow(step.text, self.is_game)
                if step.action == "call":
                    for name in LOST:
                        point.lose(name)
            for other in function.next[block]:
                if before[other] is None:
                    before[other] = point.copy()
                    todo.append(other)
                elif before[other].meet(point):
                    todo.append(other)

    def write(self, i, text):
        """The C of step `i` with the best way for each load and store."""
        if i not in self.points or "(" not in text:
            return text
        point = self.points[i].copy()

        def choose(match):
            what, base, index, more = match.groups()
            number = point.number(base)
            if index:
                second = point.number(index)
                number = None if number is None or second is None else number + second
            if number is not None:
                address = number + int(more, 16) & 0xFFFFFFFF
                if address & ~31 == QUEUE and what.startswith("store"):
                    return f"queue{what[5:]}("
                near = START <= address < END
                return match[0] if not near else f"near_{match[0]}"
            if point.is_sure(base) or index and point.is_sure(index):
                return f"near_{match[0]}"
            if not self.is_game:
                return match[0]
            if not index:
                point.sure.add(base)
            return f"check_{match[0]}"

        return re.sub(r"(queue\w*\(), ", r"\1", ACCESS.sub(choose, text))
