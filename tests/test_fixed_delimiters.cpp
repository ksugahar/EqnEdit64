#include "tex_parser.h"
#include "latex_emitter.h"
#include "mathml_emitter.h"
#include "office_html.h"
#include <iostream>
#include <stdexcept>
#include <string>

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
int main() {
    using namespace eqnedit;
    for (const std::string base : {"\\big", "\\Big", "\\bigg", "\\Bigg"}) {
        for (const std::string suffix : {"", "l", "r", "m"}) {
            const std::string command = base + suffix;
            for (const std::string delimiter : {"(", ")", "[", "]", "|", "\\{", "\\}", "\\langle", "\\rangle"}) {
                const auto input = command + " " + delimiter;
                std::string error;
                auto tree = parse_latex(input, nullptr, &error, true);
                require(bool(tree), "strict sized delimiter parse failed");
                const auto once = tree_to_latex(*tree);
                require(once.find(command + " " + delimiter) != std::string::npos,
                        "exact delimiter command lost");
                auto reopened = parse_latex(once, nullptr, &error, true);
                require(bool(reopened) && tree_to_latex(*reopened) == once,
                        "sized delimiter not a fixed point");
                require(tree_to_mathml(*tree).find("minsize=") != std::string::npos,
                        "fixed size absent from MathML");
                require(latex_to_powerpoint_math(input).find("<m:d>") == std::string::npos,
                        "fixed token became grow-to-content delimiter");
            }
            for (const std::string argument : {"x", "\\alpha", ".", "", "{x}"}) {
                std::string error;
                require(!parse_latex(command + " " + argument, nullptr, &error, true) && !error.empty(),
                        "invalid sized delimiter argument accepted");
            }
            require(bool(parse_latex(command)), "half-typed delimiter broke interactive parsing");
            auto partial = parse_latex(command + " x");
            require(bool(partial) && tree_to_latex(*partial).find('x') != std::string::npos &&
                    tree_to_mathml(*partial).find("minsize=") == std::string::npos,
                    "interactive invalid argument lost its ordinary token");
        }
    }
    for (const std::string tex : {"\\mathbf{(x)}", "\\color{red}{(x)}"}) {
        const auto math = latex_to_powerpoint_math(tex);
        require(math.find("<m:d>") != std::string::npos,
                "styled parentheses lost their delimiter structure");
        require(math.find("<m:t") != std::string::npos &&
                math.find("<a:t") == std::string::npos,
                "PowerPoint math text is not canonical m:t");
    }
    /* Accents and slash fractions keep their form in Office XML. */
    for (const std::string mark : {"\\smile", "\\frown"}) {
        const auto math = latex_to_powerpoint_math("\\overset{" + mark + "}{x}");
        require(math.find("<m:acc>") != std::string::npos &&
                math.find("<m:limLow>") == std::string::npos,
                "an overset accent moved below its base");
    }
    require(latex_to_powerpoint_math("{}^{a}/{}_{b}").find(
                "<m:type m:val=\"skw\"/>") != std::string::npos,
            "a slash fraction lost its slash");
    require(latex_to_powerpoint_math("\\frac{a}{b}").find("<m:type") ==
                std::string::npos,
            "a stacked fraction gained a fraction type");
    require(latex_to_powerpoint_math("\\sum{x}^2").find("<m:sSup>") !=
                std::string::npos,
            "a scripted operator body lost its exponent");
    /* A sign in braces is a base like any other; the operator itself takes
     * what follows as its body. */
    for (const std::string tex : {"\\mathord{\\sum}^2x", "{\\sum}^2x",
                                  "{\\int}_ax", "\\overline{\\sum}x",
                                  "\\left({\\int}_a^bx\\right)"})
        require(latex_to_powerpoint_math(tex).find("<m:nary>") ==
                    std::string::npos,
                "a braced operator sign swallowed the term after it");
    for (const std::string tex : {"\\sum^2x", "\\int_ax", "\\sum_i^nx",
                                  "\\textcolor{red}{\\int_a^bx}"})
        require(latex_to_powerpoint_math(tex).find("<m:nary>") !=
                    std::string::npos,
                "an operator with limits lost its body");
    for (const std::string sign : {"sum", "prod", "coprod", "bigcup", "bigcap",
                                   "int", "iint", "iiint", "oint", "oiint",
                                   "oiiint"})
        require(latex_to_powerpoint_math("\\mathord{\\" + sign + "}_ax")
                        .find("<m:sSub>") != std::string::npos,
                "PowerPoint refused an operator sign in \\mathord");
    /* The inner operator owns the term, also behind a function and in a
     * fence, and no operator is left with an empty body. */
    for (const std::string tex : {"\\sum_i\\sum_jx", "\\sum_i\\int_a^bx+y",
                                  "\\sin\\sum_ix", "\\sum_i\\sin\\sum_jx",
                                  "(\\sum_ix)y", "\\sum_i(\\sum_jx+y)z",
                                  "\\left(\\prod_i\\sum_jx\\right)y"})
        require(latex_to_powerpoint_math(tex).find("<m:e></m:e></m:nary>") ==
                    std::string::npos,
                "a nested operator lost its body");
    /* What each body holds: the term inside, the rest of the row outside. */
    auto bodies = [](const std::string& tex) {
        const std::string math = latex_to_powerpoint_math(tex);
        std::string seen;
        for (size_t at = 0; at < math.size();) {
            const size_t end = math.find('>', at);
            const std::string tag = math.substr(at, end + 1 - at);
            if (tag == "<m:nary>" || tag == "<m:func>") seen += '(';
            if (tag == "</m:nary>" || tag == "</m:func>") seen += ')';
            at = end + 1;
            const size_t next = math.find('<', at);
            if (tag.rfind("<m:t", 0) == 0 && tag[4] != 'y')
                seen += math.substr(at, next - at);
            at = next;
            if (at == std::string::npos) break;
        }
        return seen;
    };
    for (const auto& [tex, wanted] :
         std::vector<std::pair<std::string, std::string>>{
             {"\\sum_i\\sum_jx+y", "(i(jx))+y"},
             {"\\sin\\sum_ix+y", "(sin(ix))+y"},
             {"\\sum_i(\\sum_jx+y)z=w", "(i((jx)+y)z)=w"},
             {"\\sum_i\\sin xy", "(i(sinx)y)"}}) {
        const std::string actual = bodies(tex);
        if (actual != wanted)
            throw std::runtime_error(tex + ": actual " + actual +
                                     ", expected " + wanted);
    }
    std::cout << "PASS: fixed delimiter commands, TeX fixed points, styled fences and canonical math text\n";
}
