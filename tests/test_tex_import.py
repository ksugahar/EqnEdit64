"""TeX that opens with another meaning, or not at all.

Guards: constructs the editor does not write itself keep their content and
    order when read; settings such as column letters and row distances never
    become content; what cannot be kept is named; an equation beyond the
    nesting limit is refused, never cut short and never fatal.
Assumes: only the headless module; no window, clipboard or Office program.
"""
from __future__ import annotations

import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "build"))

from eqnedit_core import (  # noqa: E402
    Equation, MAX_NESTING_DEPTH, normalize_paste, tex_normalize,
    tex_to_mathml, tex_to_office_mathml_fragment, tex_to_svg,
)

MATRIX = r"\begin{matrix}%s\end{matrix}"
ALIGNED = r"\begin{aligned}%s\end{aligned}"
BINOM = r"\left(" + MATRIX % r"n\\k" + r"\right)"

# (input, TeX written back).  Spaces are ignored.
READ = (
    # Columns, positions and row distances are settings.
    (r"\begin{array}{cc}a&b\\c&d\end{array}", MATRIX % r"a&b\\c&d"),
    (r"\begin{array}[t]{l@{\;}|*{2}{r}}a&b\\c&d\end{array}",
     MATRIX % r"a&b\\c&d"),
    (r"\left[\begin{array}{c}a\\b\end{array}\right]",
     r"\left[" + MATRIX % r"a\\b" + r"\right]"),
    (r"\begin{alignat}{2}a&=b\\c&=d\end{alignat}", ALIGNED % r"a&=b\\c&=d"),
    (r"\begin{aligned}[t]a&=b\end{aligned}", ALIGNED % "a&=b"),
    (r"\begin{bmatrix*}[r]1\\2\end{bmatrix*}",
     r"\left[" + MATRIX % r"1\\2" + r"\right]"),
    (r"\begin{smallmatrix}a&b\end{smallmatrix}", MATRIX % "a&b"),
    (r"\begin{dcases}a&b\\c&d\end{dcases}",
     r"\begin{cases}a&b\\c&d\end{cases}"),
    (r"\begin{aligned}a\\[3pt]b\\*[-0.5 em]c\\ [2\jot]d\end{aligned}",
     ALIGNED % r"a\\b\\c\\d"),
    (r"\begin{matrix}a\\[1ex]b\end{matrix}", MATRIX % r"a\\b"),
    (r"a\\[3pt]b", ALIGNED % r"a\\b"),
    # A bracket that holds no length, or stands on the next line, is content.
    (r"\begin{aligned}a\\[x]+b\end{aligned}", ALIGNED % r"a\\[x]+b"),
    ("\\begin{aligned}a\\\\\n[3pt]\\end{aligned}", ALIGNED % r"a\\[3pt]"),
    (r"\cfrac[l]{a}{b}", r"\frac{a}{b}"),
    (r"\cfrac{a}{b}", r"\frac{a}{b}"),
    # Stacked pairs and fractions written between their parts.
    (r"\binom{n}{k}", BINOM), (r"\dbinom nk", BINOM),
    (r"{n\choose k}", BINOM), (r"{n\atop k}", MATRIX % r"n\\k"),
    (r"a\over b", r"\frac{a}{b}"),
    (r"x+{a+1\over b\sqrt{c}}y", r"x+\frac{a+1}{b\sqrt{c}}y"),
    (r"{\sum_i a\over b}", r"\frac{\sum_{i}a}{b}"),
    (r"\left(a\over b\right)", r"\left(\frac{a}{b}\right)"),
    (r"\begin{matrix}a\over b&c\end{matrix}", MATRIX % r"\frac{a}{b}&c"),
    (r"\sum_{\substack{i<n\\[1pt]j<m}}x",
     r"\sum_{" + MATRIX % r"i<n\\j<m" + "}x"),
    (r"\stackrel{a}{=}", r"\overset{a}{=}"),
    (r"A\xrightarrow{f}B", r"A\overset{f}{\rightarrow}B"),
    (r"A\xleftarrow[g]{}B", r"A\underset{g}{\leftarrow}B"),
    (r"A\xrightarrow[g]{f}B",
     r"A\underset{g}{\overset{f}{\rightarrow}}B"),
    # Spaces keep their width.
    (r"\cfrac[]{a}{b}", r"\frac{a}{b}"), (r"\cfrac[ l ]{a}{b}", r"\frac{a}{b}"),
    # A bracket that is no option of its environment is content.
    (r"\begin{aligned}{[r]}&=x\end{aligned}", ALIGNED % "[r]&=x"),
    (r"\begin{aligned}{[t]}&=x\end{aligned}", ALIGNED % "[t]&=x"),
    (r"\begin{split}[t]&=x\end{split}", ALIGNED % "[t]&=x"),
    (r"a\\[\alpha]b", ALIGNED % r"a\\[\alpha]b"),
    (r"a\\[2\pi]b", ALIGNED % r"a\\[2\pi]b"),
    (r"a\\[3PT]b", ALIGNED % r"a\\b"),
    (r"a\\[1em plus 2pt minus 1fil]b", ALIGNED % r"a\\b"),
    (r"a\hspace{1em plus 2pt}b", r"a\hspace{1em}b"),
    (r"a\hspace{1em plus 1 fil}b", r"a\hspace{1em}b"),
    (r"a\hspace{1em plus - 2 fill minus 1pt}b", r"a\hspace{1em}b"),
    (r"a\\[\topskip]b", ALIGNED % r"a\\b"),
    (r"a\\[-2\medmuskip]b", ALIGNED % r"a\\b"),
    ("\\cfrac[l% ]\n]{a}{b}", r"\frac{a}{b}"),
    # The option and the columns may stand on lines of their own.
    ("\\begin{array}\n[t]{cc}a&b\\end{array}", MATRIX % "a&b"),
    ("\\begin{array}[ t ]% note\n{cc}a&b\\end{array}", MATRIX % "a&b"),
    ("\\begin{alignedat}\n[t]{2}a&=b\\end{alignedat}", ALIGNED % "a&=b"),
    (r"\begin{array}cab\end{array}", MATRIX % "ab"),
    (r"\begin{array}[t]Cab\end{array}", MATRIX % "ab"),
    (r"a\\[--1pt]b", ALIGNED % r"a\\b"),
    (r"a\hspace{- -1em}b", r"a\hspace{1em}b"),
    (r"a\\[\fill]b", ALIGNED % r"a\\b"),
    (r"a\\[2\fill]b", ALIGNED % r"a\\b"),
    (r"a\\[\dimen0]b", ALIGNED % r"a\\b"),
    (r"a\\[\dimexpr1pt+2pt\relax]b", ALIGNED % r"a\\b"),
    ("\\begin{aligned}\n[t]&=x\\end{aligned}", ALIGNED % "[t]&=x"),
    (r"a\hspace{1 true cm}b", r"a\hspace{1cm}b"),
    (r"\begin{rcases}a&b\end{rcases}",
     r"\left." + MATRIX % "a&b" + r"\right\}"),
    (r"a\pmod{n}", r"a\left(\operatorname{mod}\,n\right)"),
    (r"a\hspace{2cm}b", r"a\hspace{2cm}b"),
    (r"a\hspace*{ -1.5 em }b", r"a\hspace{-1.5em}b"),
    (r"a\kern2pt b", r"a\hspace{2pt}b"), (r"a\mkern-3mu b", r"a\mspace{-3mu}b"),
    (r"a\mspace{18mu}b", r"a\mspace{18mu}b"),
    # A comment is no content, whatever it holds.
    ("$x$ % note", "x"), ("% first {\n$$x+1$$", "x+1"),
    ("a% \\\\ {\n+b", "a+b"), ("x\\% y", r"x\%y"),
    ("\\alpha% c\nb", r"\alphab"),
    # Control characters of a damaged paste.
    ("a\x01b\x7f", "ab"), ("\\alpha\x01b", r"\alphab"),
    ("\\\x01x", r"\ x"),
)

# (input, commands named as lost)
LOST = (
    (r"\boxed{x}", [r"\boxed"]), (r"\phantom{x}y", [r"\phantom"]),
    (r"a\foo{x}\foo b", [r"\foo"]), (r"x\label{eq:1}\tag{2}", [r"\label", r"\tag"]),
    (r"\begin{array}{c}\hline a\end{array}", [r"\hline"]),
    (r"\hspace{\textwidth}x", [r"\hspace"]), (r"\eqref{eq:1}", [r"\eqref"]),
    (r"\begin{tikzpicture}x\end{tikzpicture}", [r"\begin{tikzpicture}"]),
    (r"a\hspace{1em plus x}b", [r"\hspace"]),
    (r"\mathop{x}\limits_a", [r"\mathop"]), (r"\mathrel{x}", [r"\mathrel"]),
    (r"\operatorname*{argmax}_x f", [r"\operatorname*"]),
    ("".join("\\z" + chr(97 + i // 26) + chr(97 + i % 26) for i in range(99)),
     ["\\za" + chr(97 + i) for i in range(20)] + ["..."]),
    (r"\begin{gather*}a\\b\end{gather*}", []), (r"\frac{a}{b}\nonumber", []),
)

PASTED = (
    ("a+\\begin{equation}b\\end{equation}+c",
     "a+\\begin{equation}b\\end{equation}+c"),
    ("As shown,\n\\begin{equation}E=mc^{2}\\end{equation}\nwhere", "E=mc^{2}"),
    ("α+\\begin{equation}b\\end{equation}+c",
     "α+\\begin{equation}b\\end{equation}+c"),
    ("abc+\\begin{equation}b\\end{equation}",
     "abc+\\begin{equation}b\\end{equation}"),
    ("x＝\\begin{equation}b\\end{equation}+c",
     "x＝\\begin{equation}b\\end{equation}+c"),
    ("２＋\\begin{equation}b\\end{equation}",
     "２＋\\begin{equation}b\\end{equation}"),
    ("Voilà \\begin{equation}x\\end{equation}", "x"),
    ("次式\\begin{equation}x\\end{equation}", "x"),
    ("% \\begin{equation}old\\end{equation}\n\\begin{equation}x\\end{equation}",
     "x"),
    ("\\begin{equation}x % \\end{equation}\n+y\\end{equation}",
     "x % \\end{equation}\n+y"),
)


def compact(tex: str) -> str:
    return "".join(tex.split())


def main() -> int:
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(errors="backslashreplace")
    failures: list[str] = []
    checks = 0

    def expect(actual, expected, what: str) -> None:
        nonlocal checks
        checks += 1
        if actual != expected:
            failures.append(f"{what}: actual {actual!r}, expected {expected!r}")

    def raises(call, what: str) -> None:
        try:
            actual = call()
        except RuntimeError as error:
            expect("maximum-nesting-depth" in str(error), True, f"reason: {what}")
        else:
            expect(actual[:60], "refused", what)

    for source, wanted in READ:
        first = Equation()
        expect(first.load_latex(source), True, f"open {source!r}")
        saved = first.latex()
        expect(compact(saved), compact(wanted), f"read {source!r}")
        expect(first.ignored_commands(), [], f"lost in {source!r}")
        again = Equation()
        expect(again.load_latex(saved), True, f"reopen {saved!r}")
        expect(again.latex(), saved, f"second save of {source!r}")
        if not re.search(r"\{[^{}]*\\(over|choose|atop)|\{\[", source):
            # Braces that only group are not saved.
            expect(again.caret_stops(), first.caret_stops(),
                   f"structure of {source!r}")
        ET.fromstring(tex_to_svg(source))
        ET.fromstring(tex_to_mathml(source))

    # Commands left on the page were read as ordinary letters before.
    for source, names in LOST:
        equation = Equation()
        expect(equation.load_latex(source), True, f"open {source!r}")
        expect(equation.ignored_commands(), names, f"named in {source!r}")
    equation = Equation()
    equation.load_latex(r"\phantom{x}y\eqref{eq:1}")
    expect(compact(equation.latex()), "y", "invisible content and names")
    equation.load_latex("x")
    expect(equation.ignored_commands(), [], "names of an earlier equation")

    for source, wanted in PASTED:
        expect(normalize_paste(source), wanted, f"paste {source!r}")
    equation.load_latex(PASTED[0][0])
    expect(compact(equation.latex()), "a+b+c", "equation inside a formula")

    # Nothing to insert leaves the selection alone.
    for nothing in ("% note", r"\label{a}", "", " ", r"{\label{a}}", "{{}}",
                    r"\textcolor{red}{\label{a}}", r"\mathbf{\label{a}}"):
        equation = Equation()
        equation.load_latex("abc")
        equation.select_all()
        expect(equation.insert_latex(nothing), False, f"insert {nothing!r}")
        expect((equation.latex(), equation.has_selection(), equation.can_undo()),
               ("abc", True, False), f"equation after inserting {nothing!r}")

    typed = Equation()
    typed.insert_text("a\x01b")
    expect(typed.latex(), "ab", "typed control character")

    def space(tex: str) -> float:
        return float(re.search(r'mspace width="([-0-9.]+)em"',
                               tex_to_mathml(tex)).group(1))

    for length, em in (("1em", 1.0), ("10pt", 1.0), ("1cm", 2.8453),
                       ("1in", 7.227), ("999cm", 20.0), ("-9em", -0.1667)):
        expect(space(r"\hspace{%s}" % length), em, f"width of {length}")
    expect(space(r"\mspace{18mu}"), 1.0, "width of 18mu")

    # The canvas and the picture leave the same room.
    def drawn(tex: str) -> float:
        equation = Equation()
        equation.load_latex(tex)
        return equation.metrics()[0]

    for tex, em in ((r"a\hspace{2em}b", 2.0), (r"a\hspace{-9em}b", -3 / 18),
                    (r"a\mspace{9mu}b", 0.5)):
        wide = drawn(tex) - drawn("ab")
        expect(round(wide / (drawn(r"a\quad b") - drawn("ab")), 2),
               round(em, 2), f"room drawn for {tex!r}")

    # The picture is as wide as its ink; an italic f leans past its advance.
    for source in ("f", "x+f", r"\frac{f}{f}", "abc"):
        equation = Equation()
        equation.load_latex(source)
        box = float(re.search(r'viewBox="0 0 ([0-9.]+)', tex_to_svg(source)).group(1))
        expect(round(abs(box - equation.metrics()[0]), 2), 0.0,
               f"SVG width of {source!r}")

    # Infix commands in nested groups add up; side by side they do not.
    for infix in (r"\over y", r"\choose y", r"\atop y"):
        equation = Equation()
        nested = "{" * 160 + "x" + (infix * 190 + "}") * 160
        expect(equation.load_latex(nested), False, f"open nested {infix}")
        expect(equation.last_error(), "maximum-nesting-depth", f"nested {infix}")
    beside = Equation()
    expect(beside.load_latex(("{x" + r"\over y" * 90 + "}") * 4), True,
           "infix groups side by side")

    # Beyond the limit: refused by every entry, whatever nests, however deep.
    for opening, closing in ((r"\sqrt{", "}"), (r"\sqrt ", ""), (r"\hat ", ""),
                             (r"\frac 1", ""), (r"\sum ", ""), ("{", "}"),
                             (r"a\over ", ""), (r"a\choose ", ""),
                             (r"\left(", r"\right)")):
        for count in (MAX_NESTING_DEPTH + 5, 3000, 30000):
            if opening == "{" and count < 3000:
                continue            # bare groups are no levels
            source = opening * count + "x" + closing * count
            name = f"{count} x {opening!r}"
            equation = Equation()
            equation.load_latex("kept")
            expect(equation.load_latex(source), False, f"open {name}")
            expect(equation.last_error(), "maximum-nesting-depth", name)
            expect(equation.insert_latex(source), False, f"paste {name}")
            expect(equation.latex(), "kept", f"equation after {name}")
            for call in (tex_normalize, tex_to_mathml, tex_to_svg,
                         tex_to_office_mathml_fragment):
                raises(lambda: call(source), f"{call.__name__} of {name}")
    unbraced = Equation()
    expect(unbraced.load_latex(r"\sqrt " * (MAX_NESTING_DEPTH - 1) + "x"), True,
           "unbraced roots within the limit")
    expect(unbraced.latex().count(r"\sqrt"), MAX_NESTING_DEPTH - 1, "their count")

    for failure in failures[:40]:
        print("FAIL", failure[:400])
    print(f"{'FAIL' if failures else 'ok   '} {checks} TeX import checks, "
          f"{len(failures)} failed")
    return int(bool(failures))


if __name__ == "__main__":
    raise SystemExit(main())
