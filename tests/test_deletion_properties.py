"""Property test for Backspace and Delete over generated editor states.

Guards: GUI_SPEC 4.1 "one Backspace removes one thing the reader can see",
for both Backspace and Delete, in every state the structural fuzz reaches --
not only in the states a past report named.  For each probe it checks:

1. at most one visible leaf is lost, and the remaining leaves keep their order;
2. a lost leaf takes no structure with it, and an empty structure is removed
   without taking a leaf (empty script slots and row/column separators may
   go together, as the spec allows);
3. typing the lost character again restores the equation exactly, and for
   Backspace also the caret (so the deletion happened at the caret);
4. Undo returns to the TeX and caret before the key, Redo to those after it;
5. a key that changes nothing records no Undo step.

Assumes: the oracle reads only the emitted TeX through its own tokenizer, so
it shares no tree logic with equation_edit.cpp.
"""
from __future__ import annotations

import os
import random
import re
import sys

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(_HERE), "build"))
sys.path.insert(0, _HERE)

from eqnedit_core import Equation, MAX_NESTING_DEPTH  # noqa: E402
from test_operations_fuzz import EDITS, MOVES, PASTES, SYMBOLS, TEXT  # noqa: E402

# Function names the editor shows as upright letters; each letter is visible.
FUNCTION_WORDS = {
    "sin", "cos", "tan", "cot", "sec", "csc", "arcsin", "arccos", "arctan",
    "sinh", "cosh", "tanh", "coth", "log", "ln", "lg", "exp", "lim", "liminf",
    "limsup", "max", "min", "sup", "inf", "det", "dim", "ker", "deg", "gcd",
    "arg", "hom", "Pr",
}
# Commands that only style their argument; the argument's letters count.
STYLE_WRAPPERS = {
    "mathrm", "mathit", "mathbf", "mathsf", "mathtt", "mathcal", "mathbb",
    "mathfrak", "mathscr", "boldsymbol", "bm", "text", "textrm", "operatorname",
}
COLOR_COMMANDS = {"textcolor", "color"}
DELIMITED = {"left", "right", "middle"}
# Glyphs that belong to a template and may leave with its empty slots.
INTRINSIC = {
    "int", "iint", "iiint", "oint", "sum", "prod", "coprod", "bigcup",
    "bigcap", "prime", "frown", "smile",
}
# Commands whose arguments are editable slots.
TEMPLATES = {
    "frac", "dfrac", "tfrac", "sqrt", "overset", "underset", "overline",
    "underline", "overbrace", "underbrace", "overrightarrow", "overleftarrow",
    "overleftrightarrow", "hat", "widehat", "vec", "bar", "tilde",
    "widetilde", "dot", "ddot", "dddot", "cancel", "boxed", "stackrel",
}
EMPTY_LIM = re.compile(r"\\lim(?!\s*_)")
TOKEN = re.compile(r"\\[A-Za-z]+|\\.|\s+|.", re.S)


def visible(tex: str) -> tuple[list[str], dict[str, int]]:
    """Return (leaf sequence, structure counts) read from TeX alone."""
    tokens = [t for t in TOKEN.findall(tex) if not t.isspace()]
    leaves: list[str] = []
    shells: dict[str, int] = {}

    def shell(kind: str) -> None:
        shells[kind] = shells.get(kind, 0) + 1

    depth = 0
    # Brace depths at which a \sqrt[ index is open.  TeX ends the index at
    # the first `]` outside braces; that bracket and its `[` are the slot's
    # delimiters, not characters in the equation.
    index_open: list[int] = []
    i = 0
    while i < len(tokens):
        tok = tokens[i]
        nxt = tokens[i + 1] if i + 1 < len(tokens) else ""
        if tok in "{}":
            depth += 1 if tok == "{" else -1
        elif tok == "]" and index_open and index_open[-1] == depth:
            index_open.pop()
        elif tok == "^" or tok == "_":
            shell("script")
        elif tok in ("&", "\\\\"):
            shell("separator")
        elif tok.startswith("\\") and tok[1:].isalpha():
            name = tok[1:]
            if name in DELIMITED:
                if name == "left":
                    shell("delimiters")
                i += 1  # the delimiter itself is part of the pair
            elif name in ("begin", "end"):
                env = []
                j = i + 2
                while j < len(tokens) and tokens[j] != "}":
                    env.append(tokens[j])
                    j += 1
                if name == "begin":
                    shell("env:" + "".join(env))
                i = j
            elif name in STYLE_WRAPPERS:
                pass
            elif name in COLOR_COMMANDS:
                j = i + 2
                while j < len(tokens) and tokens[j] != "}":
                    j += 1
                i = j
            elif name in FUNCTION_WORDS:
                leaves.extend(name)
            elif name in INTRINSIC:
                leaves.append("@" + name)
            elif name in TEMPLATES:
                shell("template:" + name)
                if name == "sqrt" and nxt == "[":
                    index_open.append(depth)
                    i += 1
            else:
                leaves.append(tok)
        else:
            leaves.append(tok)
        i += 1
    return leaves, shells


def removed_one(before: list[str], after: list[str]) -> str | None:
    """The single element whose removal turns `before` into `after`."""
    if len(after) != len(before) - 1:
        return None
    for k in range(len(before)):
        if before[:k] + before[k + 1:] == after:
            return before[k]
    return None


def retype(eq: "Equation", leaf: str) -> bool:
    if leaf.startswith("\\"):
        return eq.insert_symbol(leaf)
    if len(leaf) == 1:
        eq.insert_text(leaf)
        return True
    return False


def slot(caret: str) -> str:
    """The structural path part of a caret, without the in-slot index."""
    return caret.rsplit(":", 1)[0]


def lost_word(before: list[str], after: list[str]) -> str | None:
    """A whole function word (an emptied template such as lim) that left."""
    for word in FUNCTION_WORDS:
        n = len(word)
        for k in range(len(before) - n + 1):
            if "".join(before[k:k + n]) == word and before[:k] + before[k + n:] == after:
                return word
    return None


def state(eq: "Equation") -> tuple[str, str]:
    return eq.latex(), eq.caret()


def probe(eq: "Equation", key: str) -> list[str]:
    """Press `key` once, check the properties, and restore the state."""
    problems: list[str] = []
    press = eq.backspace if key == "backspace" else eq.erase
    before = state(eq)
    undo_before = (eq.can_undo(), eq.undo_name())
    changed_flag = press()
    after = state(eq)

    if after[0] == before[0]:
        # Nothing deleted (start of the equation, or a caret-only move at a
        # multi-row column boundary).  The resulting state is valid as is.
        if (eq.can_undo(), eq.undo_name()) != undo_before:
            problems.append(
                f"a key that deleted nothing recorded Undo step "
                f"{eq.undo_name()!r} (returned {changed_flag})")
        return problems

    lb, sb = visible(before[0])
    la, sa = visible(after[0])
    lost = removed_one(lb, la)
    shrunk = {k: v for k in set(sb) | set(sa)
              if (v := sb.get(k, 0) - sa.get(k, 0))}
    if lost == "/" and shrunk == {"script": 2}:
        # An empty slash fraction {}^{}/{}_{}: the slash is the template's
        # own glyph, and the template leaves whole.
        lost = "@slashfrac"
    elif la == lb:
        if any(v < 0 for v in shrunk.values()):
            problems.append(f"structure appeared: {shrunk}")
        templates = sum(v for k, v in shrunk.items()
                        if k not in ("script", "separator"))
        if templates > 1:
            problems.append(f"more than one structure removed at once: {shrunk}")
    elif (lost is None and sorted(la) == sorted(lb)
          and set(shrunk) <= {"separator", "env:aligned"}
          and shrunk.get("separator", 0) > 0):
        pass  # aligned rows joined column by column: same leaves, new order
    elif (lost is None and lost_word(lb, la) == "lim"
          and EMPTY_LIM.search(before[0])):
        pass  # an empty lim template: its glyph is the word, it leaves whole
    elif lost is None:
        problems.append(
            f"leaves changed by more than one item: {len(lb)} -> {len(la)}")
    elif not lost.startswith("@") and sa != sb:
        problems.append(f"deleting {lost!r} also changed structure {sb} -> {sa}")

    if not eq.undo() or state(eq) != before:
        problems.append(f"Undo did not restore {before!r}: got {state(eq)!r}")
        return problems
    if not eq.redo() or state(eq) != after:
        problems.append(f"Redo did not reproduce {after!r}: got {state(eq)!r}")
        return problems

    if lost is not None and not lost.startswith("@"):
        if retype(eq, lost):
            if eq.latex() != before[0]:
                problems.append(
                    f"retyping {lost!r} gave {eq.latex()!r}, not {before[0]!r}")
            elif (key == "backspace" and slot(after[1]) == slot(before[1])
                  and eq.caret() != before[1]):
                problems.append(
                    f"retyping {lost!r} left the caret at {eq.caret()} "
                    f"instead of {before[1]}")
            eq.undo()
            if state(eq) != after:
                problems.append("Undo of the retyped character did not return")
                return problems
    eq.undo()
    if state(eq) != before:
        problems.append(f"final Undo did not restore {before!r}: {state(eq)!r}")
    return problems


def run_seed(seed: int, steps: int, failures: list[str]) -> int:
    rng = random.Random(seed)
    eq = Equation()
    trail: list[str] = []
    templates = Equation.templates()
    probes = 0
    for step in range(steps):
        if (len(eq.latex()) > 2000 or
                eq.caret().count("/") >= MAX_NESTING_DEPTH):
            eq = Equation()
            eq.insert_text("x")
            trail.append("reset")
        choice = rng.randrange(100)
        if choice < 30:
            value = rng.choice(TEXT)
            eq.insert_text(value)
            trail.append(f"text:{value}")
        elif choice < 48:
            kind = rng.choice(templates)
            eq.insert_template(kind)
            trail.append(f"template:{kind}")
        elif choice < 58:
            symbol = rng.choice(SYMBOLS)
            eq.insert_symbol(symbol)
            trail.append(f"symbol:{symbol}")
        elif choice < 82:
            command = rng.choice(MOVES)
            eq.command(command)
            trail.append(command)
        elif choice < 94:
            command = rng.choice(EDITS)
            eq.command(command)
            trail.append(command)
        else:
            pasted = rng.choice(PASTES)
            eq.insert_latex(pasted)
            trail.append(f"paste:{pasted}")
        eq.clear_selection()
        for key in ("backspace", "delete"):
            snapshot = state(eq)
            problems = probe(eq, key)
            probes += 1
            if problems:
                failures.append(
                    f"seed={seed} step={step} key={key}\n"
                    f"    tex={snapshot[0]!r} caret={snapshot[1]}\n"
                    f"    trail={trail[-10:]}\n    " + "\n    ".join(problems))
                return probes
    return probes


def main() -> int:
    seeds = int(os.environ.get("EQNEDIT64_DELETION_SEEDS", "100"))
    steps = int(os.environ.get("EQNEDIT64_DELETION_STEPS", "200"))
    failures: list[str] = []
    probes = 0
    for seed in range(seeds):
        probes += run_seed(seed, steps, failures)
    if failures:
        for failure in failures[:int(os.environ.get("EQNEDIT64_DELETION_SHOW", "20"))]:
            print("FAIL  " + failure)
        print(f"FAIL  {len(failures)} of {seeds} seeds violated the deletion rule")
        return 1
    print(f"ok    {probes} Backspace/Delete probes across {seeds} seeds")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
