#include "latex_emitter.h"
#include "tex_parser.h"
#include <iostream>

int main() {
    for (const auto& sample : {
            std::pair<eqnedit::Embellishment, const char*>{eqnedit::EM_HAT, "\\hat{"},
            {eqnedit::EM_RARROW, "\\vec{"}, {eqnedit::EM_OBAR, "\\bar{"},
            {eqnedit::EM_DOT, "\\dot{"}, {eqnedit::EM_DDOT, "\\ddot{"}}) {
        for (const char* input : {"x", "a+b", "a^{2}", "x_{i}"}) {
            auto base = eqnedit::parse_latex(input);
            const auto body = eqnedit::tree_to_latex(*base);
            auto mark = std::make_unique<eqnedit::EmbellNode>();
            mark->embellType = sample.first;
            mark->content = std::move(base->children);
            eqnedit::LineNode line;
            line.children.push_back(std::move(mark));
            const auto tex = eqnedit::tree_to_latex(line);
            if (tex != std::string(sample.second) + body + "}" ||
                tex != eqnedit::tree_to_latex(*eqnedit::parse_latex(tex))) {
                std::cerr << "Decoration attachment: " << input << " -> " << tex << '\n';
                return 4;
            }
        }
    }
    /* Strict export reads names as written and skips comments. */
    for (const auto& strict : {
            std::pair<const char*, bool>{"\\begin{align*}a&=b\\end{align*}", true},
            {"x % {\n+y", true}, {"\\begin{matrix*}x\\end{matrix*}", false},
            {"\\begin{matrix*}x\\end{matrix}", false},
            {"\\begin{array}{c}x\\end{array}", false},
            {"\\binom{n}{k}", false}, {"\\phantom{x}", false}}) {
        std::string error;
        const bool accepted =
            eqnedit::parse_latex(strict.first, nullptr, &error, true) != nullptr;
        if (accepted != strict.second) {
            std::cerr << "Strict export of " << strict.first << ": accepted "
                      << accepted << ", expected " << strict.second << ' '
                      << error << '\n';
            return 5;
        }
    }
    for (const char* input : {"f'(x)", "x''", "x'''", "x'^{2}"}) {
        if (eqnedit::tree_to_latex(*eqnedit::parse_latex(input)) != input) {
            std::cerr << "Legacy prime spelling changed: " << input << '\n';
            return 3;
        }
    }
    for (const auto& sample : {
            std::pair<const char*, const char*>{"a^{2}{}'", "a^{2}{}^{\\prime }"},
            {"{a+b}'", "{a+b}^{\\prime }"},
            {"{a+b}''", "{a+b}^{\\prime \\prime }"},
            {"{a^{2}}'''", "{a^{2}}^{\\prime \\prime \\prime }"},
            {"{a+b}'_{i}", "{a+b}_{i}^{\\prime }"},
            {"{a+b}'^{2}", "{a+b}^{\\prime 2}"}}) {
        const auto first = eqnedit::tree_to_latex(*eqnedit::parse_latex(sample.first));
        const auto second = eqnedit::tree_to_latex(*eqnedit::parse_latex(first));
        if (first != sample.second || first != second) {
            std::cerr << sample.first << " -> " << first << " -> " << second << '\n';
            return 2;
        }
    }
    for (auto kind : {eqnedit::EM_PRIME, eqnedit::EM_DPRIME,
                      eqnedit::EM_TPRIME, eqnedit::EM_BPRIME}) {
        for (const char* input : {"a^{2}", "x_{i}^{n}", "\\frac{a}{b}",
                                  "a+b", "\\mathbf{x}", "x", "\\alpha",
                                  "\\lim", "\\sum", "\\prod", "\\coprod", "\\bigcup", "\\bigcap",
                                  "\\int", "\\iint", "\\iiint", "\\oint", "\\oiint", "\\oiiint"}) {
            auto base = eqnedit::parse_latex(input);
            auto mark = std::make_unique<eqnedit::EmbellNode>();
            mark->embellType = kind;
            mark->content = std::move(base->children);
            eqnedit::LineNode line;
            line.children.push_back(std::move(mark));
            const auto tex = eqnedit::tree_to_latex(line);
            const auto reopened = eqnedit::tree_to_latex(*eqnedit::parse_latex(tex));
            if (tex.find("^{\\prime") == std::string::npos ||
                tex.find('\'') != std::string::npos || tex != reopened) {
                std::cerr << input << " -> " << tex << " -> " << reopened << '\n';
                return 1;
            }
            std::cout << tex << '\n';
        }
    }
    std::cout << "PASS: 20 accent bases, 76 prime bases, 6 grouped imports, 4 legacy spellings\n";
}
