"""Ordinary TeX, structure identity and Office form of the shared tree.

Guards: TeX written by people, by AI tools or by an earlier release keeps its
    meaning when it is read; two templates never share one saved spelling;
    selecting inside ``cases`` takes the whole block.
Assumes: only the headless module; no window, clipboard or Office program.

The round-trip fuzz starts from equations the editor built itself, so it can
not see an input spelling the editor never writes.  These inputs are written
out by hand for that reason.
"""
from __future__ import annotations

import re
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "build"))

from eqnedit_core import (  # noqa: E402
    Equation, MAX_NESTING_DEPTH, tex_to_mathml, tex_to_office_mathml_fragment,
)


def compact(tex: str) -> str:
    return "".join(tex.split())


# (input, TeX that must be written back).  Spaces are ignored.
SCRIPTED_BODIES = (
    (r"\sum{x}^2", r"\sum x^{2}"),
    (r"\sum{x}_i", r"\sum x_{i}"),
    (r"\sum{x}_i^2+y", r"\sum x_{i}^{2}+y"),
    (r"\int{x}^2 dx", r"\int x^{2}dx"),
    (r"\int_0^1{f}^2dx", r"\int_{0}^{1}f^{2}dx"),
    (r"\sqrt[\sum{x}^2]{y}", r"\sqrt[\sum x^{2}]{y}"),
    # Exactly what 3.1.8 saved for the square of a subscripted term.
    (r"\sum _{i = 1}^{n} {x_{i}}^{2}", r"\sum_{i=1}^{n}{{x_{i}}^{2}}"),
    (r"\int {x_{i}}^{2}dx", r"\int{{x_{i}}^{2}dx}"),
    (r"\sum{}^{a}/{}_{b}", r"\sum{{}^{a}/{}_{b}}"),
    # A braced group without a script is still the whole body.
    (r"\sum{x}a", r"\sum{x}a"),
    (r"\sum{x^2}a", r"\sum{x^{2}}a"),
    (r"\sum{x}{}^{2}", r"\sum{x}{}^{2}"),
)


def caret_point(equation: Equation) -> tuple[float, float]:
    x, top, bottom = equation.caret_geometry()[:3]
    return x, 0.5 * (top + bottom)


def load(tex: str) -> Equation:
    equation = Equation()
    if not equation.load_latex(tex):
        raise AssertionError(f"rejected {tex!r}")
    return equation


def main() -> int:
    failures: list[str] = []
    checks = 0

    def expect(actual, expected, what: str) -> None:
        nonlocal checks
        checks += 1
        if actual != expected:
            failures.append(f"{what}: actual {actual!r}, expected {expected!r}")

    for source, wanted in SCRIPTED_BODIES:
        first = load(source)
        expect(compact(first.latex()), compact(wanted), f"read {source!r}")
        again = load(first.latex())
        expect(again.latex(), first.latex(), f"second save of {source!r}")
        expect(again.caret_stops(), first.caret_stops(),
               f"structure after reopening {source!r}")
    grouped = load(r"\sum{x}'")
    expect(compact(grouped.latex()), r"\sumx'", "apostrophe on a group")

    # A prime after a subscript is the superscript of the same base, and one
    # typed as a separate character stays separate when saved and reopened.
    for source, wanted in (
            (r"x_i'", r"x_{i}^{\prime}"),
            (r"{x}_i'", r"x_{i}^{\prime}"),
            (r"{x}_i''", r"x_{i}^{\prime\prime}"),
            (r"x_i'^2", r"x_{i}^{\prime2}"),
            (r"\mathord{\int}_i'", r"{\mathord{\int}}_{i}^{\prime}"),
            (r"x_i{'}", r"x_{i}{'}"),
            (r"x_i^2{'}", r"x_{i}^{2}{'}"),
            # In either order, and on every kind of atom.
            (r"x'", r"x'"),
            (r"x'_i", r"x'_{i}"),
            (r"x''_i^2", r"x''^{2}_{i}"),
            (r"x'^2", r"x'^{2}"),
            (r"x^{\prime}", r"x^{\prime}"),
            (r"f'(x)'", r"f'(x)'"),
            (r"\sin'x", r"\sin^{\prime}x"),
            (r"x{'}", r"x{'}"),
            (r"''x", r"''x"),
            (r"\text{don't}", r"\text{don't}"),
            # Not TeX, but nothing typed is dropped.
            (r"x_i'^2_j", r"x_{i}^{\prime2}{}_{j}"),
            (r"x_i_j", r"x_{i}{}_{j}"),
            (r"x^2^3", r"x^{2}{}^{3}"),
            (r"_j", r"{}_{j}"),
            (r"{}^{a}/{}_{b}{'}", r"{}^{a}/{}_{b}{'}"),
            # As saved by 3.1.11: both subscripts and the fraction survive.
            (r"x_{i}'_{j}", r"x_{i}{'}_{j}"),
            (r"x_{i}''_{j}", r"x_{i}{'}{'}_{j}"),
            (r"{}^{a}/{}_{b}'", r"{}^{a}/{}_{b}{'}")):
        first = load(source)
        expect(compact(first.latex()), wanted, f"prime in {source!r}")
        again = load(first.latex())
        expect(again.latex(), first.latex(), f"second save of {source!r}")
        expect(again.caret_stops(), first.caret_stops(),
               f"structure after reopening {source!r}")

    # The same on the canvas; Backspace takes one prime at a time.
    for before, marks, wanted, undone in (
            ("x", "'", "x'", "x"),
            ("x", "'''", "x'''", "x''"),
            (r"x_i", "'", r"x_{i}^{\prime}", r"x_{i}"),
            (r"x_i", "''", r"x_{i}^{\prime\prime}", r"x_{i}^{\prime}"),
            (r"x^2", "'", r"x^{2\prime}", r"x^{2}"),
            (r"x^2", "''", r"x^{2\prime\prime}", r"x^{2\prime}"),
            (r"x_i^2", "'", r"x_{i}^{2\prime}", r"x_{i}^{2}"),
            (r"x'^2", "'", r"x'^{2\prime}", r"x'^{2}"),
            (r"x_{}", "'", r"x_{}^{\prime}", r"x_{}"),
            (r"x''''", "", r"x^{\prime\prime\prime\prime}", "x'''"),
            (r"\sin", "'", r"\sin^{\prime}", r"\sin"),
            (r"\frac{a}{b}", "'", r"{\frac{a}{b}}^{\prime}", r"\frac{a}{b}"),
            ("", "'", "'", "")):
        typed = load(before)
        for mark in marks:
            typed.insert_text(mark)
        saved = typed.latex()
        expect(compact(saved), wanted, f"{marks!r} typed after {before!r}")
        expect(load(saved).latex(), saved, f"second save of {saved!r}")
        expect(load(saved).caret_stops(), typed.caret_stops(),
               f"structure of {saved!r}")
        if before and marks:
            typed.undo()
            typed.redo()
            expect(typed.latex(), saved, f"undo and redo of {saved!r}")
        typed.backspace()
        expect(compact(typed.latex()), undone, f"Backspace after {saved!r}")
        typed.insert_text("w")
        expect(compact(typed.latex()), undone + "w",
               f"typing after Backspace on {saved!r}")
    blank = Equation()
    for key in "x '":
        blank.insert_text(key)
    expect("{'}" in blank.latex(), True, f"apostrophe after a blank: {blank.latex()!r}")
    word = Equation()
    for key in "sin'x":
        word.insert_text(key)
    expect(compact(word.latex()), r"\sin^{\prime}x", "sin'x typed")
    # A template, too, takes the whole name and only the name.
    for before, kind, wanted in (
            ("sin", "sup", r"\sin^{2}"), ("asinh", "sub", None),
            ("xsin", "sup", None), ("log", "sub", r"\log_{2}"),
            ("sin", "prime", r"\sin^{\prime}"),
            ("sin", "overline", r"\overline{\sin}"),
            ("ab", "sup", "ab^{2}"), ("12", "sup", "12^{2}")):
        word = Equation()
        for key in before:
            word.insert_text(key)
        plain = compact(word.latex())
        word.insert_template(kind)
        if kind in ("sup", "sub"):
            word.insert_text("2")
        saved = word.latex()
        if wanted is not None:
            expect(compact(saved), wanted, f"{kind} after {before!r}")
        expect("operatorname" in saved, "operatorname" in plain,
               f"name kept whole in {saved!r}")
        expect(load(saved).latex(), saved, f"second save of {saved!r}")

    # Closed surface and volume integral signs are drawn from standard TeX.
    for sign, code in (("oiint", "\u222f"), ("oiiint", "\u2230")):
        for outer in (r"\operatorname{a%sb}", r"\mathrm{a%sb}"):
            source = outer % (r"\mathord{" + "\\" + sign + "}")
            first = load(source)
            expect("\\" + sign in first.latex(), False,
                   f"package needed by {first.latex()!r}")
            expect(code in tex_to_mathml(first.latex()) or
                   f"&#x{ord(code):X};" in tex_to_mathml(first.latex()), True,
                   f"sign kept in {first.latex()!r}")
            again = load(first.latex())
            expect(again.latex(), first.latex(), f"second save of {source!r}")
            expect(again.caret_stops(), first.caret_stops(),
                   f"structure of {source!r}")

    # A sign that stands alone is not the operator with its limits and body.
    for sign in ("sum", "prod", "coprod", "bigcup", "bigcap", "int", "iint",
                 "iiint", "oint", "oiint", "oiiint"):
        source = "\\mathord{\\" + sign + "}_ax"
        first = load(source)
        expect(compact(first.latex()), "{\\mathord{\\" + sign + "}}_{a}x",
               f"read {source!r}")
        again = load(first.latex())
        expect(again.latex(), first.latex(), f"second save of {source!r}")

    # Reading must not repeat work per level.  Doubling per level would need
    # 2^60 steps here; the bound is far above any linear reading time.
    for opening, closing in ((r"{}^a/{", "}"), (r"{}^{a}/{}_{", "}^{c}"),
                             (r"\sum{", "}^{2}")):
        nested = "x"
        for level in range(1, 61):
            nested = opening + nested + closing
            started = time.perf_counter()
            load(nested)
            if time.perf_counter() - started > 1.0:
                break
        expect(level, 60, f"levels of {opening!r} read within one second each")

    # The depth limit counts operators in a root index as it counts them
    # anywhere else, and both entry points agree at every depth.
    for operator in (r"\sum ", r"\int ", r"\sqrt["):
        tail = "]{y}" * (1 if operator != r"\sqrt[" else 0)
        for count in range(MAX_NESTING_DEPTH - 4, MAX_NESTING_DEPTH + 6):
            if operator == r"\sqrt[":
                source = operator * count + "x" + "]{y}" * count
            else:
                source = r"\sqrt[" + operator * count + "x" + tail
            opened = Equation().load_latex(source)
            expect(opened, Equation().insert_latex(source),
                   f"load and paste disagree on {count} x {operator!r}")
            if count > MAX_NESTING_DEPTH:
                expect(opened, False, f"{count} x {operator!r} in an index")
            if count == MAX_NESTING_DEPTH - 4:
                expect(opened, True, f"{count} x {operator!r} in an index")

    # Whatever is accepted can be saved and read again, at every depth.  The
    # groups that only belong to the spelling must not use up levels.
    half = MAX_NESTING_DEPTH // 2
    for opening, closing, levels in (
            (r"\sum{", "}^2", 2), (r"\int{", "}_i", 2),
            (r"\sqrt[{", "}]{y}", 1), (r"{\color{red}", "}", 1),
            (r"\sqrt{", "}", 1), (r"{}^{", "}/{}_{b}", 1)):
        for wrap in ("%s", r"\sqrt[%s]{y}", r"\frac{%s}{b}"):
            limit = (MAX_NESTING_DEPTH - (wrap != "%s")) // levels
            for count in (half - 1, half, half + 1, limit - 1, limit,
                          limit + 1):
                source = wrap % (opening * count + "x" + closing * count)
                name = f"{count} x {opening!r} in {wrap!r}"
                equation = Equation()
                opened = equation.load_latex(source)
                expect(opened, count <= limit, f"load of {name}")
                expect(Equation().insert_latex(source), opened,
                       f"paste of {name}")
                if opened:
                    again = Equation()
                    expect(again.load_latex(equation.latex()), True,
                           f"reopening {name}")
                    expect(again.latex() == equation.latex(), True,
                           f"second save of {name}")

    # The same for everything the editor itself can nest, with marks that
    # need a group of their own in the innermost slot.
    for kind in Equation.templates():
        nested = Equation()
        while nested.insert_template(kind):
            pass
        if nested.caret().count("/") < half - 2:
            continue                # does not nest in its first slot
        for mark in ("x", r"\prime", r"\frown", "]"):
            nested.insert_latex(mark)
            again = Equation()
            opened = again.load_latex(nested.latex())
            expect(opened, True, f"reopening {kind} nested to the limit "
                   f"around {mark!r}")
            if opened:
                expect(again.latex() == nested.latex(), True,
                       f"second save of nested {kind} around {mark!r}")
            nested.undo()

    # Enter and Tab wrap the whole equation in rows, which needs a level.
    for action in ("new_line", "alignment_tab"):
        for count in (MAX_NESTING_DEPTH - 1, MAX_NESTING_DEPTH):
            for filling in ("x", ""):
                wrapped = load(r"\sqrt{" * count + filling + "}" * count)
                before = wrapped.latex()
                fits = count < MAX_NESTING_DEPTH
                name = f"{action} around {count} roots holding {filling!r}"
                expect(getattr(wrapped, action)(), fits, name)
                expect(wrapped.can_undo(), fits, f"Undo entry of {name}")
                if not fits:
                    expect(wrapped.latex() == before, True, f"refused {name}")
                    expect(wrapped.last_error(), "maximum-nesting-depth", name)
                expect(Equation().load_latex(wrapped.latex()), True,
                       f"reopening after {name}")
    replaced = load("a" + r"\sqrt{" * MAX_NESTING_DEPTH +
                    "}" * MAX_NESTING_DEPTH)
    replaced.select_all()
    expect(replaced.new_line(), True, "Enter over a selected deep equation")
    kept = load("a" + r"\sqrt{" * MAX_NESTING_DEPTH +
                "}" * MAX_NESTING_DEPTH)
    kept.select_all()
    expect(kept.alignment_tab(), False, "Tab over a selected deep equation")
    rows = load(r"\begin{aligned}" + r"\sqrt{" * (MAX_NESTING_DEPTH - 1) +
                "x" + "}" * (MAX_NESTING_DEPTH - 1) + r"\end{aligned}")
    expect(rows.new_line(), True, "Enter beside existing rows at the limit")
    expect(Equation().load_latex(rows.latex()), True, "reopening those rows")

    # A row container holds 99 rows, whichever side Enter comes from.
    for count in (98, 99):
        for place in ("move_home", "move_end", "inside", "selection"):
            full = load("a" + r"\begin{aligned}" + r"\\".join(["x"] * count) +
                        r"\end{aligned}" if place == "selection" else
                        r"\begin{aligned}" + r"\\".join(["x"] * count) +
                        r"\end{aligned}")
            if place == "inside":
                full.move_end()
                full.move_left()
            elif place == "selection":
                full.move_home()
                full.select_step_right()
            else:
                getattr(full, place)()
            before = full.latex(), full.caret()
            name = f"Enter with {count} rows, {place}"
            expect(full.new_line(), count < 99, name)
            expect(full.can_undo(), count < 99, f"Undo entry of {name}")
            expect(full.latex().count(r"\\"), 98, f"rows after {name}")
            if count == 99:
                expect((full.latex(), full.caret()), before, f"refused {name}")
                expect(full.last_error(), "", f"reason of {name}")
                expect(full.has_selection(), place == "selection",
                       f"selection after {name}")

    wide = load("x")
    while wide.latex().count("&") < 98:
        expect(wide.alignment_tab(), True, "Tab below 99 columns")
    before = wide.latex(), wide.caret()
    expect(wide.alignment_tab(), False, "Tab with 99 columns")
    expect((wide.latex(), wide.caret()), before, "refused Tab")

    # Bare groups are written without braces; what they hold must not run
    # into their neighbours.
    for source, wanted in (
            (r"{\sum x}{\sum y}z", r"\sum{x}\sum{y}z"),
            (r"{\sum x}a", r"\sum{x}a"),
            (r"\sum{x}{''}", r"\sum{x}{'}{'}"),
            (r"\sum{x}{'a}", r"\sum{x}{'}a"),
            (r"{{}^{a}}/{}_{b}", r"{}^{a}{/}{}_{b}")):
        first = load(source)
        expect(compact(first.latex()), wanted, f"save of {source!r}")
        expect(load(first.latex()).latex(), first.latex(),
               f"second save of {source!r}")
    for before in (r"\text{w}", r"\sin", r"\mathbf{x}", r"\textcolor{red}{x}",
                   r"\operatorname{foo}"):
        for marks in ("'", "''", "'b"):
            typed = load(before)
            typed.insert_text(marks)
            again = load(typed.latex())
            expect(again.latex(), typed.latex(),
                   f"{marks!r} typed after {before!r}")
            expect(again.caret_stops(), typed.caret_stops(),
                   f"structure of {marks!r} typed after {before!r}")
    # Words of their own stay words of their own.
    def ungrouped(source: str) -> str:
        return re.sub(r"</?mrow/?>", "", tex_to_mathml(source))

    for source in (r"\sin\cos x", r"\operatorname{sin}\operatorname{h}x",
                   r"\operatorname{li}\operatorname{m}x", r"\sin{\cos}x",
                   r"{\sin}{\cos}x", r"\text{a }\text{ b}",
                   r"\mathrm{x}\mathrm{y}", r"\mathit{x}\mathit{y}",
                   r"\sum{\sin}\cos", r"\log\sin'"):
        words = load(source)
        for saved in (words.latex(), words.select_all() and
                      words.selection_latex()):
            # Bare braces are not saved, so rows that only group may differ.
            expect(ungrouped(saved) == ungrouped(source), True,
                   f"meaning of {source!r} saved as {saved!r}")
            if "{\\" not in source:
                expect(load(saved).caret_stops(), words.caret_stops(),
                       f"structure of {source!r} saved as {saved!r}")

    # Also when the second word was typed beside a word that was read.
    typed = load(r"\text{a }")
    typed.move_end()
    typed.insert_styled_text(" b", "text")
    expect(load(typed.latex()).latex(), typed.latex(), "two texts, one typed")
    expect(tex_to_mathml(typed.latex()).count("<mspace") +
           tex_to_mathml(typed.latex()).count("<mtext"), 4,
           "both spaces of two texts, one typed")

    # Bold is kept on every character, not only on letters.
    for inner in [chr(c) for c in range(0x21, 0x7F)
                  if chr(c) not in "\\{}%#$_&^~"] + [
                      r"\{", r"\}", r"\%", r"\#", r"\$", r"\_", r"\&",
                      "0.5", "-1", "x=2", "12'"]:
        for source in (rf"\mathbf{{{inner}}}", rf"a\mathbf{{{inner}}}^2",
                       rf"\mathbf{{{inner}}}{{'}}b"):
            saved = load(source).latex()
            expect(load(saved).latex(), saved, f"second save of {source!r}")
            # Each character is saved in a wrapper of its own, and a styled
            # script base in braces of its own.
            if "^2" not in source and len(inner.lstrip("\\")) == 1:
                expect(load(saved).caret_stops(), load(source).caret_stops(),
                       f"structure of saved {source!r}")
            expect(tex_to_mathml(saved).count('"bold"'),
                   tex_to_mathml(source).count('"bold"'),
                   f"bold characters of saved {source!r}")
            expect(tex_to_mathml(source).count('"bold"') > 0, True,
                   f"bold in {source!r}")
    # ^ and ~ stay themselves in every style, and saving settles at once.
    for style in ("vector", "roman", "italic", "text", "function"):
        for sign, relation in (("^", "\u2227"), ("~", "\u223c"),
                               ("\\", "\u2216")):
            typed = Equation()
            typed.insert_styled_text("x" + sign + "y", style)
            saved = typed.latex()
            expect(load(saved).latex(), saved, f"{style} {sign} saved twice")
            shown = tex_to_mathml(saved)
            expect((sign in shown, relation in shown), (True, False),
                   f"{style} {sign} saved as {saved!r}")
    # Only inside text braces does {} belong to the command before it.
    for name in ("asciitilde", "asciicircum", "backslash"):
        sign = r"\text" + name
        for tail in ("{}^a/{}_b", "{}^2", "{}'", "{}_i"):
            source = r"\text" + sign + tail
            expect(ungrouped(source),
                   ungrouped(r"\text{" + sign + "}" + tail),
                   f"reading {source!r}")
            expect(ungrouped(load(source).latex()), ungrouped(source),
                   f"meaning of saved {source!r}")
            for outer in (r"\operatorname{%s}", r"\text{%s}",
                          r"\operatorname{\sqrt{%s}}", r"\mathbf{%s}"):
                nested = outer % source
                braced = outer % (r"\text{" + sign + "}" + tail)
                expect(ungrouped(nested), ungrouped(braced),
                       f"reading {nested!r}")
        fraction = tex_to_mathml(r"\frac" + sign + "{}x")
        expect(fraction.index("</mfrac>") < fraction.index(">x<"),
               True, rf"x after \frac{sign}{{}}")
    for style in ("mathbf", "mathrm", "mathit", "bm"):
        for tail in ("'", "''", "'a", "a'"):
            source = "\\" + style + "{" + r"\textasciitilde" + (
                " " if tail[0] == "a" else "") + tail + "}"
            expect(ungrouped(load(source).latex()), ungrouped(source),
                   f"meaning of saved {source!r}")
    expect(">b<" in tex_to_mathml(r"\text{\textasciitilde{b}}"), True,
           "a group with content after a text sign")
    # What a style cannot change in TeX is still the same character after
    # saving, in a spelling that TeX accepts.
    shown = {"\u00b1": r"\pm", "\u00d7": r"\times", "\u00f7": r"\div",
             "\u00ac": r"\neg", "\u00e9": "\\text{\u00e9}",
             "\u222b": r"\mathord{\int}", "\u2211": r"\mathord{\sum}",
             "\u220f": r"\mathord{\prod}", "\u211d": r"\mathbb{R}",
             "\u2102": r"\mathbb{C}", "^": r"\text{\textasciicircum}",
             "~": r"\text{\textasciitilde}"}
    glyphs = lambda e: re.findall(r">([^<>\s]+)<", e.svg())
    for style, command in (("vector", "mathbf"), ("roman", "mathrm"),
                           ("italic", "mathit"), ("function", "operatorname")):
        for sign, spelling in shown.items():
            for text in (sign, "x" + sign + "y", sign + sign, sign + "'"):
                typed = Equation()
                typed.insert_styled_text(text, style)
                saved = typed.latex()
                again = load(saved)
                name = f"{style} {text!r} saved as {saved!r}"
                expect(again.latex(), saved, "second save of " + name)
                expect(glyphs(again), glyphs(typed), "glyphs of " + name)
                if text == sign and (style != "function" or
                                     spelling.startswith(
                                         (r"\text{", r"\mathbb", r"\mathord"))):
                    expect(compact(saved), "\\%s{%s}" % (command, spelling),
                           "spelling of " + name)
    # The braces of \\mathord take a prime or a script as any group does.
    for source, plain in ((r"\mathord{\int}'_i", r"\mathord{\int}_i^{\prime}"),
                          (r"\mathord{\sum}'", r"\mathord{\sum}^{\prime}"),
                          (r"\mathord{\int}''x",
                           r"\mathord{\int}^{\prime\prime}x"),
                          (r"\mathbf{\mathord{\int}'}",
                           r"\mathbf{\mathord{\int}^{\prime}}")):
        same = lambda tex: re.sub(r"</?mrow/?>", "", tex_to_mathml(tex))
        expect(same(source), same(plain), f"prime of {source!r}")
        expect(same(load(source).latex()), same(source), f"save of {source!r}")
        expect(load(load(source).latex()).latex(), load(source).latex(),
               f"second save of {source!r}")
    for source in (r"{\sum{}{}}_i", r"{{\sum}{}}_i", r"\text{\sum{}{}}_i",
                   r"{\int{}{}}^2", r"{\lim{}{}}_i"):
        expect(same(load(source).latex()), same(source),
               f"scripts beside {source!r}")
    apart = load(r"\mathord{\int}")
    apart.insert_text("'")
    expect(glyphs(load(apart.latex())), glyphs(apart),
           "an apostrophe typed after an operator sign")
    for source in (r"\mathord{\int}x", r"a\mathord{ \sum }_{i}b"):
        sign = load(source)
        expect(load(sign.latex()).latex(), sign.latex(),
               f"second save of {source!r}")
        expect(r"\mathord{" in sign.latex(), True, f"save of {source!r}")
    expect(compact(load(r"\mathbf{\int}x").latex()), r"\int{}x",
           "a styled operator command stays an operator")
    expect(compact(load(r"\mathbf{\wedge\sim}").latex()),
           r"\mathbf{\wedge}\mathbf{\sim}", "bold relations")
    for sign in "-*<>=+":
        typed = Equation()
        typed.insert_styled_text(sign, "vector")
        expect(load(typed.latex()).latex(), typed.latex(),
               f"typed bold {sign} saved twice")
    for bar in (r"\mathbf{/}", r"\mathrm{/}"):
        source = "{}^{a}" + bar + "{}_{b}"
        saved = load(source).latex()
        expect(compact(saved), source, f"slash between scripts, {bar}")
        expect(tex_to_mathml(saved), tex_to_mathml(source), f"look of {bar}")

    expect(compact(load(r"\mathbf{12}").latex()), r"\mathbf{1}\mathbf{2}",
           "bold number")
    typed = Equation()
    typed.insert_text("x=2")
    typed.select_all()
    typed.restyle_selection("vector")
    expect(compact(typed.latex()), r"\mathbf{x}\mathbf{=}\mathbf{2}",
           "bold applied to a selection")
    many = load(r"{\sum x}" * (MAX_NESTING_DEPTH + 1))
    expect(Equation().load_latex(many.latex()), True,
           "reopening more grouped sums than there are levels")
    pasted = load(r"\sum{x}")
    pasted.insert_latex("{'}{'}")
    expect(load(pasted.latex()).latex(), pasted.latex(),
           "apostrophe groups pasted after a sum")

    # An overset accent stays above its base in both MathML forms.
    for symbol, code in ((r"\smile", "2323"), (r"\frown", "2322")):
        for convert in (tex_to_mathml, tex_to_office_mathml_fragment):
            xml = convert(r"\overset{%s}{x}" % symbol)
            expect(("<mover>" in xml, "<munder>" in xml, code in ascii(xml)),
                   (True, False, True), f"{convert.__name__} of {symbol}")

    # Different templates that look alike keep different spellings.
    def script_with_prime(kind: str) -> Equation:
        equation = Equation()
        equation.insert_text("x")
        equation.insert_template(kind)
        equation.insert_latex(r"\prime")
        equation.move_out()
        return equation

    def stacked(symbol: str) -> Equation:
        equation = Equation()
        equation.insert_template("over")
        if not compact(equation.latex()).startswith(r"\overset{}{"):
            raise AssertionError(f"over template is {equation.latex()!r}")
        equation.insert_text("x")
        equation.next_slot()
        equation.insert_latex(symbol)
        equation.move_out()
        return equation

    def separate_scripts() -> Equation:
        equation = Equation()
        equation.insert_template("sup")
        equation.next_slot()
        equation.insert_text("a")
        while equation.move_out():
            pass
        equation.move_end()
        equation.insert_text("/z")
        equation.insert_template("sub")     # takes z as its base
        equation.prev_slot()
        equation.move_end()
        equation.backspace()
        while equation.move_out():
            pass
        if compact(equation.latex()).replace("{/}", "/") != "{}^{a}/{}_{}":
            raise AssertionError(f"scripts around a slash: {equation.latex()!r}")
        return equation

    def apostrophe_after_body(power: bool) -> Equation:
        equation = Equation()
        equation.insert_template("sum")
        while equation.latex() and not compact(equation.latex()).endswith("}x"):
            equation.insert_text("x")
            if compact(equation.latex()).endswith("}x"):
                break
            equation.undo()
            if not equation.next_slot():
                raise AssertionError("sum template has no body slot")
        equation.move_out()
        equation.insert_text("'")
        if power:
            equation.insert_template("sup")
            equation.insert_text("2")
            equation.move_out()
        return equation

    def apostrophes_after_body(kind: str, count: int) -> Equation:
        equation = Equation()
        equation.insert_template(kind)
        equation.next_slot()
        equation.next_slot()
        equation.insert_text("x")
        equation.move_out()
        equation.insert_text("'" * count + "a")
        return equation

    def letter_between() -> Equation:
        equation = apostrophe_after_body(False)
        equation.backspace()
        equation.insert_text("w")
        equation.insert_text("'")
        return equation

    lookalikes = {
        **{f"{count} apostrophes after {kind}":
               apostrophes_after_body(kind, count)
           for kind in ("sum", "int") for count in (1, 2, 3)},
        "letter between a sum and an apostrophe": letter_between(),
        "apostrophe after a sum": apostrophe_after_body(False),
        "apostrophe with a power after a sum": apostrophe_after_body(True),
        "superscript holding a prime": script_with_prime("sup"),
        "decoration": load(r"x^{\prime}"),
        "overset holding a frown": stacked(r"\frown"),
        "overset holding a smile": stacked(r"\smile"),
        "scripts around a slash": separate_scripts(),
    }
    for name, live in lookalikes.items():
        reopened = load(live.latex())
        expect(reopened.caret_stops(), live.caret_stops(),
               f"{name} {live.latex()!r}")
        expect(reopened.latex(), live.latex(), f"{name} spelling")
        reopened.move_end()
        while live.move_out():
            pass
        live.move_end()
        live.backspace()
        reopened.backspace()
        expect(reopened.latex(), live.latex(), f"Backspace on {name}")

    # `cases` is one structure for selection, whichever way it is selected.
    for name, remove in (("Delete", lambda e: e.erase()),
                         ("Backspace", lambda e: e.backspace()),
                         ("selection delete", lambda e: e.delete_selection())):
        block = Equation()
        block.insert_text("a")
        block.insert_template("cases")
        block.insert_text("x")
        block.select_containing_structure()
        expect(r"\begin{cases}" in block.selection_latex(), True,
               f"{name}: selected {block.selection_latex()!r}")
        remove(block)
        expect(compact(block.latex()), "a", f"{name} of selected cases")
    dragged = load(r"a\begin{cases}x & y \\ z & w\end{cases}")
    dragged.move_home()
    dragged.move_right()        # after a
    dragged.move_right()        # first cell
    start = caret_point(dragged)
    for _ in range(3):
        dragged.next_slot()     # last cell
    dragged.move_end()
    end = caret_point(dragged)
    dragged.begin_pointer_selection(*start)
    dragged.extend_pointer_selection(*end)
    dragged.end_pointer_selection()
    expect(r"\begin{cases}" in dragged.selection_latex(), True,
           f"drag across cells selected {dragged.selection_latex()!r}")
    dragged.erase()
    expect(compact(dragged.latex()), "a", "Delete after a drag across cells")

    if failures:
        print(f"FAIL  {len(failures)} of {checks}")
        for failure in failures:
            print("  " + failure)
        return 1
    print(f"ok    {checks} checks: ordinary TeX, look-alikes, cases selection")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
