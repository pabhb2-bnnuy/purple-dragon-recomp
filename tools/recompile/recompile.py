"""Translates the game's program (PowerPC) to C, one function at a time.

    python recompile.py <spyro06.elf> <output folder>

The ELF comes from the player's own disc: `purple-extract extract <image> <folder> "*.elf"`.
The output is the game's code in another form, so it is copyrighted like the original: keep it out
of the repository. docs/architecture.md explains how it fits with the rest.

- program.py reads the ELF, instructions.py knows what each instruction does, and registers.py what
  functions pass to each other. decimals.py and addresses.py find the fastest way to do it on a PC.
  This file joins them and writes the C.
- frame_steps.txt lists the instructions that only worked at 30 frames per second.
"""
import argparse
import bisect
import collections
import dataclasses
import functools
import pathlib
import re

from addresses import Addresses
from decimals import Decimal, Kept
from instructions import Reader, gather_flags
from program import Program, signed
from registers import BIT, FLAGS, OWN, SHARED, STACK, Function, Passing, names, reads

FLAG_NAMES = ("lt", "gt", "eq", "un")
DECIMALS = re.compile(r"\b[spfg]\d+\b")
FRAME_KINDS = {"step", "keep", "blend", "noise", "speed", "part", "count", "video", "wait",
               "whole", "least", "ahead", "halfway"}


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
        reader = Reader(program, self.missing)
        self.functions = {}
        for start, (name, size) in self.starts.items():
            self.functions[start] = Function(start, name, self.steps(reader, start, start + size))
        self.passing = Passing(self.functions)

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

    def steps(self, reader, start, end):
        steps = []
        for address in range(start, end, 4):
            word = self.program.code[address]
            step = reader.read(address, word, start, end)
            if address in self.frame_steps:
                self.any_frame_rate(step, word)
            steps.append(step)
        flags = names(functools.reduce(lambda all, step: all | reads[step.text][1], steps, 0) & FLAGS)
        for step in steps:
            if step.gathers:
                step.text = gather_flags(step.gathers, flags)
        last = steps[-1]
        if last.test or last.action in ("", "call"):  # it goes on into the next function
            steps.append(dataclasses.replace(last, address=end, text="", test="", instead="",
                                             action="leave", target=end))
        self.mark_waits(steps)
        return steps

    def any_frame_rate(self, step, word):
        """Makes an instruction listed in frame_steps.txt depend on the length of the frame."""
        kind, register = self.frame_steps[step.address]
        if register is None:
            register = word >> 21 & 31
        value = f"f{register}"

        def changed(change):
            return Decimal("both", register, change, result="given")

        if kind == "count" and step.action == "call" and not step.test:
            step.test, step.instead = "g_new_count", "r3 = 0;"
        elif kind == "count" and word >> 26 == 14:
            step.text = step.text.replace(" + ", " + g_new_count * ", 1)
        elif kind == "wait" and word >> 26 == 52:
            step.add(changed(f"each_frame_wait({value})"), first=True)
        elif kind == "part" and word >> 26 == 52:
            where = step.text[step.text.index("(") + 1:step.text.rindex(",")]
            step.add(changed(f"part_of_change(loadf({where}), {value})"), first=True)
        elif kind not in ("count", "part", "wait") and (f"{value} = " in step.text
                                                        or word >> 26 == 63):
            step.add(changed(f"each_frame_{kind}({value})"))
        else:
            raise SystemExit(f"{step.address:08X}: cannot make this instruction a '{kind}'")

    def mark_waits(self, steps):
        """Some loops only look at memory until an interrupt changes it. Let ours happen there."""
        for i, step in enumerate(steps):
            if step.action != "go" or step.target > step.address:
                continue
            loop = steps[i - (step.address - step.target) // 4:i + 1]
            text = " ".join(f"{other.text} {other.test}" for other in loop)
            if (" = load" not in text
                    or any(word in text for word in ("store", "ctr", "unsupported"))
                    or any(other.action not in ("", "go") for other in loop)):
                continue
            # If it also counts, or follows a list, then it is doing something.
            written = carried = 0
            for other in loop:
                read, write = reads[other.text]
                carried |= read & ~written
                written |= write
            if not carried & written & ~FLAGS:
                step.text += " wait_for_change(c);"
                self.waits += 1

    def write(self, start):
        """The C for a function."""
        f = self.functions[start]
        after, later = {}, {}

        def transfer(i, step, now):
            after[i] = now
            return self.passing.at_call(f, i, step, now)

        taken = f.live(transfer, later.__setitem__)
        given = {i: names(self.given(f, i, now)) for i, now in after.items()}
        kept, addresses = Kept(f, given), Addresses(f)
        used = taken
        lines = []
        for i, step in enumerate(f.steps):
            if step.address in f.labels:
                lines.append(f"L_{step.address:08X}:;")
            plain = step.rest if step.decimals else step.text
            if self.is_useless(plain, later.get(i, 0)):
                plain = ""
            parts = kept.write(i), plain, self.jump(f, i, after.get(i, 0), kept)
            text = addresses.write(i, " ".join(part for part in parts if part))
            if text:
                lines.append(text)
            read, written = reads[text]
            used |= read | written
        variables = []
        for kind, first in (("uint32_t", ("r", "ctr", "ca", "lr")), ("int", FLAG_NAMES)):
            values = [name + self.first_value(name, taken) for name in names(used)
                      if name.rstrip("0123456789") in first]
            if values:
                variables.append(f"    {kind} {', '.join(values)};")
        written = set(DECIMALS.findall("\n".join(lines)))
        for kind, letters in (("float", "s"), ("Pair", "p"), ("double", "fg")):
            for letter in letters:
                start_with = kept.first_values(letter)
                values = [name + (f" = {start_with[name]}" if name in start_with else "")
                          for name in sorted(written | set(start_with), key=lambda name: int(name[1:]))
                          if name[0] == letter]
                if values:
                    variables.append(f"    {kind} {', '.join(values)};")
        if any("queue" in line for line in lines):
            variables.append("    uint8_t* queue = g_queue;")
            lines = [self.share_queue(line) for line in lines]
        lines = [line if line.startswith("L_") else "    " + line for line in lines]
        name = f.name.replace("*/", "")
        opening = [f"/* {name} */", f"void f_{start:08X}(Cpu* c) {{",
                   "    uint8_t* const memory = c->memory;"]
        return "\n".join(opening + variables + lines + ["}\n"])

    @staticmethod
    def share_queue(line):
        """Lets others add to the graphics queue too, if they may do it in this line."""
        if re.search(r"CALL\(|call_address\(|wait_for|\bstore", line):
            return f"g_queue = queue; {line} queue = g_queue;"
        return line.replace("return;", "g_queue = queue; return;")

    @staticmethod
    def is_useless(text, later):
        """Whether it only gives registers values that nobody reads."""
        does_more = re.search(r"store|unsupported|wait|zero_block|c->\w+(\[\d+\])? \S?=", text)
        return not reads[text][1] & later and not does_more

    @staticmethod
    def first_value(name, taken):
        if not BIT[name] & taken:
            return ""
        return f" = {place(name)}" if BIT[name] & (SHARED | STACK | OWN & ~FLAGS) else " = 0"

    def given(self, f, i, after):
        """What a step passes on, if it is a call or return, and `after` is what is read later."""
        given = f.changed[i] & self.passing.given(f, i, after)
        return given & ~BIT["lr"] if f.steps[i].action == "call" else given

    def jump(self, f, i, after, kept):
        step = f.steps[i]
        if not step.action:
            return ""
        if step.action == "go":
            text = f"goto L_{step.target:08X};"
        elif step.action == "switch":
            cases = " ".join(f"case 0x{t:08X}u: goto L_{t:08X};" for t in step.target)
            text = f"switch (ctr) {{ {cases} default: bad_address(c, ctr); return; }}"
        else:
            text = self.call_or_return(f, i, after, kept)
        if step.test:
            text = f"if ({step.test}) {{ {text} }}"
        return f"{text} else {{ {step.instead} }}" if step.instead else text

    def call_or_return(self, f, i, after, kept):
        step = f.steps[i]
        given = self.given(f, i, after)
        text = [f"{place(name)} = {name};" for name in names(given) if name[0] not in "fg"]
        text += kept.give(i)
        if step.action == "return":
            return " ".join(text + ["return;"])
        if step.action == "call":
            text.append(f"c->lr = 0x{step.address + 4:08X}u;")
        if isinstance(step.target, str):
            text.append(f"call_address(c, {step.target});")
        elif step.target in self.starts:
            text.append(f"CALL(0x{step.target:08X}u);")
        else:
            text.append(f"call_address(c, 0x{step.target:08X}u);")
        if step.action == "leave":
            return " ".join(text + ["return;"])
        text += [f"{name} = {place(name)};" for name in names(after & SHARED) if name[0] not in "fg"]
        return " ".join(text + kept.take(i))


def place(name):
    """Where the value of a variable is while it goes from a function to another."""
    if name[0] == "r":
        return f"c->r[{name[1:]}]"
    return {"eq1": "c->decimals", "ctr": "c->ctr", "ca": "c->carry", "lr": "c->lr"}[name]


def save(path, text):
    """Leaves files that did not change alone, so they are not compiled again."""
    if not path.exists() or path.read_text("utf-8") != text:
        path.write_text(text, "utf-8")


def write(translator, folder, files):
    folder.mkdir(parents=True, exist_ok=True)
    order = sorted(translator.starts)
    size = len(order) // files + 1
    for i in range(files):
        parts = [translator.write(a) for a in order[i * size:(i + 1) * size]]
        save(folder / f"game_{i:03}.c", '#include "runtime/translated.h"\n\n' + "\n".join(parts))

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
    write(translator, options.output, options.files)
    total = sum(size // 4 for _, size in program.functions.values())
    missing = sum(translator.missing.values())
    print(f"{len(program.functions)} functions, {total} instructions, {missing} not translated, "
          f"{translator.waits} loops that wait")
    for key, count in translator.missing.most_common():
        print("  ", *key, "x", count)


if __name__ == "__main__":
    main()
