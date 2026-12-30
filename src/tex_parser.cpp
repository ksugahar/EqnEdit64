/*
 * tex_parser.cpp -- LaTeX math -> shared node tree
 *
 * Recursive descent, one pass, no backtracking.  The grammar is small because
 * LaTeX math is: a sequence of atoms, each optionally carrying scripts, with a
 * handful of commands that take braced arguments.
 *
 *   seq   := atom*
 *   atom  := primary scripts?
 *   scripts := ('_' group | '^' group)*
 *   primary := char | '{' seq '}' | command
 *
 * A big operator is the one construct that reaches forward: its limits come
 * from scripts and its body is the rest of the enclosing sequence.
 */
#include "tex_parser.h"
#include "math_symbols.h"
#include "named_colors.h"
#include "tex_scan.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace eqnedit {
namespace {

bool is_letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
bool is_digit(char c) { return c >= '0' && c <= '9'; }

std::unique_ptr<CharNode> make_char(int typeface, uint32_t code, char ascii = 0) {
    auto c = std::make_unique<CharNode>();
    c->typeface = typeface;
    c->charCode = code;
    c->ch = ascii;
    return c;
}

/* Functions LaTeX sets upright and spaces as operators.  Names that also
 * exist as glyph commands (\div, \Re, \Im) belong in the symbol table, not
 * here: parse_command() consults that table first. */
bool is_function_name(const std::string& name) {
    static const char* kNames[] = {
        "arccos","arcsin","arctan","arg","cos","cosh","cot","coth","csc",
        "deg","det","dim","exp","gcd","hom","inf","ker","lg","lim","liminf",
        "limsup","ln","log","max","min","Pr","sec","sin","sinh","sup","tan",
        "tanh","curl","grad","rot","sgn","tr","diag","mod",
        /* \lim is handled as its own node so its subscript sets under it in
         * display style, so it is deliberately not in this upright-name list. */
        nullptr
    };
    for (int i = 0; kNames[i]; ++i)
        if (name == kNames[i]) return true;
    return false;
}

/* Delimiter token -> fence selector.  -1 when the token is not a delimiter. */
int fence_selector(const std::string& tok) {
    if (tok == "(" || tok == ")") return tmPAREN;
    if (tok == "[" || tok == "]") return tmBRACK;
    if (tok == "\\{" || tok == "\\}") return tmBRACE;
    if (tok == "|") return tmBAR;
    if (tok == "\\|" || tok == "\\Vert") return tmDBAR;
    if (tok == "\\langle" || tok == "\\rangle") return tmANGLE;
    if (tok == "\\lfloor" || tok == "\\rfloor") return tmFLOOR;
    if (tok == "\\lceil" || tok == "\\rceil") return tmCEIL;
    return -1;
}

/* The glyph a \left / \right / \middle delimiter token stands for.  Null for
 * the invisible delimiter "." and for anything unrecognisable. */
NodePtr delimiter_char(const std::string& tok) {
    if (tok.empty() || tok == ".") return nullptr;
    const int code = latex_symbol_codepoint(tok == "\\|" ? "\\Vert" : tok);
    if (code >= 0) {
        auto ch = make_char(typeface_for_code(uint32_t(code)), uint32_t(code));
        ch->latex = tok;
        return ch;
    }
    if (tok[0] == '\\' && tok.size() == 2)          /* \|  \{  \}  */
        return make_char(TF_SYMBOL, uint32_t(uint8_t(tok[1])), tok[1]);
    if (tok.size() == 1)
        return make_char(TF_SYMBOL, uint32_t(uint8_t(tok[0])), tok[0]);
    return nullptr;
}

class TexParser {
public:
    explicit TexParser(std::string s, bool strict = false)
        : s_(std::move(s)), p_(0), rejectUnsupported_(strict) {}

    std::unique_ptr<LineNode> parse() {
        auto root = std::make_unique<LineNode>();
        root->children = parse_seq(kTop);
        return root;
    }

    bool depth_exceeded() const { return depthExceeded_; }
    const std::string& error() const { return error_; }
    const std::vector<std::string>& ignored() const { return ignored_; }

private:
    /* Stop conditions for a sequence.  A matrix cell also ends at & and \\;
     * a fence body also ends at \middle, so the separator stays visible to
     * parse_fence() instead of being swallowed as one more atom; an optional
     * argument ends at its closing bracket. */
    enum Ctx { kTop, kBrace, kCell, kFenceBody, kOptional };

    const std::string s_;    /* owned: the caller passes a stripped temporary */
    size_t p_;
    bool rejectUnsupported_;
    int depth_ = 0;          /* recursion depth, to bound pathological nesting */
    bool depthExceeded_ = false;
    std::string error_;
    int literalSpaceDepth_ = 0; /* inside text-like braced arguments */

    int argumentDepth_ = 0;  /* unbraced arguments inside each other */
    int infixDepth_ = 0;     /* levels infix commands built in this sequence */
    std::vector<std::string> ignored_;

    /* Parse, layout, and emit are all recursive over the tree, so a deeply
     * nested paste -- \sqrt{\sqrt{...}} thousands deep -- overflowed the
     * stack and took the process down (measured: fine to ~1200, crash by
     * ~1400).  The nesting cap is set well above any real equation and well
     * below the crash.  An equation beyond it is refused as a whole, so
     * reading stops here. */
    void refuse_depth() {
        depthExceeded_ = true;
        p_ = s_.size();
    }

    /* A command that is read past without being kept.  The editor tells the
     * user, because saving the document would lose it. */
    NodePtr ignore_command(const std::string& cmd) {
        /* Enough names to tell the user; a damaged paste can hold thousands. */
        constexpr size_t kNamed = 20;
        if (ignored_.size() <= kNamed &&
            std::find(ignored_.begin(), ignored_.end(), cmd) == ignored_.end())
            ignored_.push_back(ignored_.size() < kNamed ? cmd : "...");
        return nullptr;
    }

    /* Shown by a structure that is close but not the same.  Strict export
     * refuses it instead. */
    bool refuse_approximation(const std::string& cmd) {
        if (rejectUnsupported_) error_ = "Unsupported TeX command: " + cmd;
        return rejectUnsupported_;
    }

    /* ---- lexer ---------------------------------------------------------- */

    bool eof() const { return p_ >= s_.size(); }
    char peek(size_t off = 0) const {
        return (p_ + off < s_.size()) ? s_[p_ + off] : '\0';
    }

    /* Consume one UTF-8 scalar.  Invalid sequences become U+FFFD, consuming
     * one byte, so malformed pasted text can never stall the parser. */
    uint32_t read_codepoint() {
        if (eof()) return 0;
        const unsigned char lead = static_cast<unsigned char>(s_[p_]);
        uint32_t cp = 0;
        size_t count = 1;
        uint32_t minimum = 0;
        if (lead < 0x80) {
            ++p_;
            return lead;
        }
        if ((lead & 0xE0) == 0xC0) {
            cp = lead & 0x1F; count = 2; minimum = 0x80;
        } else if ((lead & 0xF0) == 0xE0) {
            cp = lead & 0x0F; count = 3; minimum = 0x800;
        } else if ((lead & 0xF8) == 0xF0) {
            cp = lead & 0x07; count = 4; minimum = 0x10000;
        } else {
            ++p_;
            return 0xFFFD;
        }
        if (p_ + count > s_.size()) {
            ++p_;
            return 0xFFFD;
        }
        for (size_t i = 1; i < count; ++i) {
            const unsigned char next = static_cast<unsigned char>(s_[p_ + i]);
            if ((next & 0xC0) != 0x80) {
                ++p_;
                return 0xFFFD;
            }
            cp = (cp << 6) | (next & 0x3F);
        }
        p_ += count;
        if (cp < minimum || cp > 0x10FFFF || is_forbidden_control(cp) ||
            (cp >= 0xD800 && cp <= 0xDFFF))
            return 0xFFFD;
        return cp;
    }
    void skip_space() {
        for (;;) {
            if (literalSpaceDepth_ == 0) {
                while (!eof() &&
                       (s_[p_] == ' ' || s_[p_] == '\t' ||
                        s_[p_] == '\n' || s_[p_] == '\r'))
                    ++p_;
            }
            /* An unescaped percent starts a TeX comment.  Escaped `\\%`
             * reaches parse_command() and remains a visible percent sign. */
            if (eof() || s_[p_] != '%') return;
            while (!eof() && s_[p_] != '\n' && s_[p_] != '\r') ++p_;
            /* A TeX comment consumes its line ending even in a text-like
             * argument, where ordinary spaces are otherwise content. */
            if (literalSpaceDepth_ > 0) {
                if (!eof() && s_[p_] == '\r') ++p_;
                if (!eof() && s_[p_] == '\n') ++p_;
            }
        }
    }

    /* Read a command starting at the backslash: \alpha, \{, \\ . */
    std::string read_command() {
        std::string cmd = "\\";
        ++p_;                                  /* the backslash */
        if (eof()) return cmd;
        if (!is_letter(peek())) { cmd += s_[p_++]; return cmd; }
        while (!eof() && is_letter(peek())) cmd += s_[p_++];
        return cmd;
    }

    /* Peek the next command without consuming it. */
    std::string peek_command() {
        size_t save = p_;
        skip_space();
        std::string cmd;
        if (peek() == '\\') cmd = read_command();
        p_ = save;
        return cmd;
    }

    bool eat_command(const char* name) {
        size_t save = p_;
        skip_space();
        if (peek() != '\\') { p_ = save; return false; }
        std::string cmd = read_command();
        if (cmd == name) return true;
        p_ = save;
        return false;
    }

    bool at_stop(Ctx ctx) {
        skip_space();
        if (eof()) return true;
        if (ctx == kOptional) return peek() == ']';
        if ((ctx == kBrace || ctx == kFenceBody) && peek() == '}') return true;
        if (ctx == kFenceBody && peek() == '\\' &&
            peek_command() == "\\middle")
            return true;
        if (ctx == kCell) {
            if (peek() == '&' || peek() == '}') return true;
            if (peek() == '\\' && peek(1) == '\\') return true;
            std::string cmd = peek_command();
            if (cmd == "\\end") return true;
        }
        /* \right closes the fence that opened this sequence. */
        if (peek() == '\\') {
            std::string cmd = peek_command();
            if (cmd == "\\right" || cmd == "\\end" || is_infix(cmd)) return true;
        }
        return false;
    }

    /* a \over b: the whole group before the command is the numerator. */
    static bool is_infix(const std::string& cmd) {
        return cmd == "\\over" || cmd == "\\choose" || cmd == "\\atop";
    }

    /* ---- sequences ------------------------------------------------------ */

    NodeList parse_seq(Ctx ctx) {
        /* An infix command puts all before it one level down without any
         * recursion here, so the levels it builds are counted: those inside
         * the parts, then one for each command. */
        const int outside = infixDepth_;
        infixDepth_ = 0;
        NodeList out = parse_run(ctx);
        for (std::string cmd = peek_command(); is_infix(cmd);
             cmd = peek_command()) {
            eat_command(cmd.c_str());
            NodeList below = parse_run(ctx);
            if (++infixDepth_ > kMaxNestingDepth) {
                refuse_depth();
                return {};
            }
            NodePtr whole;
            if (cmd == "\\over") {
                auto f = std::make_unique<FracNode>();
                f->numer = std::move(out);
                f->denom = std::move(below);
                whole = std::move(f);
            } else {
                if (refuse_approximation(cmd)) return {};
                whole = stacked_pair(std::move(out), std::move(below),
                                     cmd == "\\choose");
            }
            out.clear();
            out.push_back(std::move(whole));
        }
        infixDepth_ = std::max(infixDepth_, outside);
        return out;
    }

    /* Two rows, in parentheses for a binomial coefficient. */
    static NodePtr stacked_pair(NodeList upper, NodeList lower, bool fenced) {
        auto m = std::make_unique<MatrixNode>();
        m->rows = 2;
        m->cols = 1;
        for (NodeList* part : {&upper, &lower}) {
            auto line = std::make_unique<LineNode>();
            line->children = std::move(*part);
            m->elements.push_back(std::move(line));
        }
        if (!fenced) return m;
        auto f = std::make_unique<FenceNode>();
        f->selector = tmPAREN;
        f->content.push_back(std::move(m));
        return f;
    }

    /* The atoms up to the end of the sequence or an infix command.  `out`
     * holds what was already read of this sequence, if anything. */
    NodeList parse_run(Ctx ctx, NodeList out = {}) {
        if (depth_ >= kMaxParserRecursion && !at_stop(ctx)) {
            /* The empty slot inside the deepest accepted template still
             * enters parse_seq once.  It consumes no structural level, so it
             * is valid; only actual content beyond the cap is rejected. */
            refuse_depth();
            return out;
        }
        ++depth_;
        struct Pop { int& d; ~Pop() { --d; } } pop{depth_};
        while (!at_stop(ctx)) {
            if (peek_command() == "\\color") {
                skip_space();
                read_command();
                auto color = parse_color();
                color->children = parse_run(ctx);
                out.push_back(std::move(color));
                break;
            }
            size_t before = p_;
            NodePtr a = parse_atom_with_scripts();
            if (!a) {
                if (p_ == before) ++p_;        /* never spin on bad input */
                continue;
            }
            /* {'} is an apostrophe that is no prime on what precedes it. */
            unwrap_apostrophe(a);
            /* A big operator takes the rest of this sequence as its body,
             * unless a braced group follows it directly: that group is the
             * whole body and the sequence goes on after it.  The emitter
             * braces a body whenever something follows it in the same slot,
             * so `\sum_{i}^{n}{x_{i}}a` keeps the `a` outside the sum. */
            if (NodeList* body = operator_body(*a)) {
                NodeList start;
                if (take_braced_body(*body, start)) {
                    out.push_back(std::move(a));
                    continue;
                }
                *body = parse_run(ctx, std::move(start));
                out.push_back(std::move(a));
                break;
            }
            out.push_back(std::move(a));
            fold_slashed_fraction(out);
        }
        return out;
    }

    /* A braced argument, or a single atom when the argument is unbraced. */
    NodeList parse_arg() {
        skip_space();
        if (rejectUnsupported_ && eof()) {
            error_ = "Missing TeX argument";
            return {};
        }
        if (peek() == '{') {
            ++p_;
            NodeList l = parse_seq(kBrace);
            skip_space();
            if (peek() == '}') ++p_;
            else if (rejectUnsupported_) error_ = "Unclosed TeX group";
            return l;
        }
        /* \sqrt\sqrt\sqrt x nests without any brace. */
        if (argumentDepth_ > kMaxNestingDepth) {
            refuse_depth();
            return {};
        }
        ++argumentDepth_;
        NodeList l;
        if (NodePtr a = parse_atom()) l.push_back(std::move(a));
        --argumentDepth_;
        return l;
    }

    static NodeList* operator_body(Node& node) {
        if (node.tag() == Node::kIntegral)
            return &static_cast<IntegralNode&>(node).body;
        if (node.tag() == Node::kBigOp)
            return &static_cast<BigOpNode&>(node).body;
        return nullptr;
    }

    /* A braced group directly after a big operator is its whole body, unless
     * it carries a script: in \sum{x}^2 the group is only the base of the
     * first term, which goes to `start`, and the body runs on from there. */
    bool take_braced_body(NodeList& body, NodeList& start) {
        skip_space();
        if (peek() != '{') return false;
        NodePtr group = parse_atom();
        if (!group) return false;
        skip_space();
        if (peek() == '^' || peek() == '_' ||
            (peek() == '\'' && literalSpaceDepth_ == 0)) {
            start.push_back(parse_scripts(std::move(group)));
            return false;
        }
        body = std::move(static_cast<LineNode&>(*group).children);
        return true;
    }

    /* An optional [..] argument, e.g. the index of \sqrt. */
    bool parse_optional(NodeList& out) {
        skip_space();
        if (peek() != '[') return false;
        ++p_;
        out = parse_seq(kOptional);
        if (peek() == ']') ++p_;
        /* The emitter braces an index that contains ']'; those braces
         * delimit the slot, they are not a group inside it. */
        if (out.size() == 1 && out[0] && out[0]->tag() == Node::kLine) {
            NodeList inner = std::move(static_cast<LineNode&>(*out[0]).children);
            out = std::move(inner);
        }
        return true;
    }

    /* ---- atoms ---------------------------------------------------------- */

    /* The emitter braces a script base that is not one atom ({}_{x},
     * {ab}_{x}); those braces delimit the base slot, they are not a group
     * inside it.  Keeping the LineNode would add a caret level the editor
     * never had, so a saved document would reopen with another structure. */
    static void set_script_base(ScriptNode& sc, NodePtr base) {
        if (base->tag() == Node::kLine) {
            NodeList* inner = &static_cast<LineNode&>(*base).children;
            /* {\text{w}}: the wrapper of a style is no level either. */
            while (inner->size() == 1 && (*inner)[0] &&
                   (*inner)[0]->tag() == Node::kLine)
                inner = &static_cast<LineNode&>(*(*inner)[0]).children;
            for (auto& n : *inner)
                if (n) sc.base.push_back(std::move(n));
            return;
        }
        sc.base.push_back(std::move(base));
    }

    NodePtr parse_atom_with_scripts() {
        skip_space();
        /* A script with nothing to stand on, _j or the second one of x_i_j,
         * has an empty base as in TeX; its content is never dropped. */
        NodePtr base = peek() == '_' || peek() == '^'
            ? std::make_unique<LineNode>() : parse_atom();
        return base ? parse_scripts(std::move(base)) : nullptr;
    }

    NodePtr parse_scripts(NodePtr base) {

        if (base->tag() == Node::kIntegral || base->tag() == Node::kBigOp) {
            attach_limits(*base);
            return base;
        }

        /* \lim's following _{...} is its condition, set underneath, not a
         * subscript beside it. */
        if (base->tag() == Node::kLim) {
            skip_space();
            if (peek() == '_') {
                ++p_;
                static_cast<LimNode&>(*base).content = parse_arg();
            }
            return base;
        }

        std::unique_ptr<ScriptNode> sc;
        /* An apostrophe is a prime on the atom before it, as in TeX: x'_i is
         * x_i^{\prime}, and {a+b}' has the prime on the whole group. */
        skip_space();
        const bool leadingPrime = literalSpaceDepth_ == 0 && peek() == '\'' &&
                                  takes_prime(*base);
        if (leadingPrime) {
            sc = std::make_unique<ScriptNode>();
            set_script_base(*sc, std::move(base));
            sc->hasSup = true;
            while (peek() == '\'') {
                ++p_;
                ++sc->apostrophes;
                sc->sup.push_back(make_char(TF_SYMBOL, 0x2032));
                skip_space();
            }
        }
        bool primesRead = leadingPrime;
        bool supRead = false;           /* a superscript written with ^ */
        bool plainSup = false;
        for (;;) {
            skip_space();
            char c = peek();
            /* x_i' is x_i^{\prime}: the prime belongs to the base, not to a
             * character of its own after the subscript.  Files of 3.1.11
             * have the bare apostrophe also where it is a character with a
             * subscript, x_{i}'_{j}, or follows a slashed fraction,
             * {}^{a}/{}_{b}'; there it stays one. */
            if (c == '\'' && literalSpaceDepth_ == 0 && sc && !sc->hasSup &&
                !sc->base.empty() && !subscript_after_primes()) {
                while (peek() == '\'') {
                    ++p_;
                    sc->sup.push_back(make_char(TF_SYMBOL, 0x2032));
                    skip_space();
                }
                sc->hasSup = primesRead = true;
                continue;
            }
            if (c != '_' && c != '^') break;
            /* A second script of a kind must not replace the first. */
            if (sc && (c == '_' ? sc->hasSub : supRead)) break;
            ++p_;
            if (!sc) {
                sc = std::make_unique<ScriptNode>();
                set_script_base(*sc, std::move(base));
            }
            if (c == '_') { sc->sub = parse_arg(); sc->hasSub = true; }
            else {
                NodeList argument = parse_arg();
                /* Doubled braces mark a superscript the author filled with
                 * primes, as opposed to the prime decoration. */
                plainSup = unwrap_group_if(argument, is_primes);
                supRead = true;
                for (auto& node : argument) sc->sup.push_back(std::move(node));
                sc->hasSup = true;
            }
        }
        if (!sc) return base;
        if (!plainSup)
            if (NodePtr primed = prime_embellishment(*sc)) return primed;
        return sc;
    }

    bool subscript_after_primes() {
        const size_t start = p_;
        while (peek() == '\'') { ++p_; skip_space(); }
        const bool found = peek() == '_';
        p_ = start;
        return found;
    }

    static bool is_char(const NodePtr& n, uint32_t code) {
        return n && n->tag() == Node::kChar &&
               static_cast<const CharNode&>(*n).charCode == code;
    }

    /* An apostrophe standing for itself and a space carry no prime. */
    static bool takes_prime(const Node& n) {
        if (n.tag() != Node::kChar) return true;
        const auto& ch = static_cast<const CharNode&>(n);
        return ch.charCode != '\'' && ch.typeface != TF_SPACE;
    }

    static bool is_primes(const NodeList& nodes) {
        if (nodes.empty() || nodes.size() > 3) return false;
        for (const auto& n : nodes)
            if (!is_char(n, 0x2032)) return false;
        return true;
    }

    static bool is_arc(const NodeList& nodes) {
        return nodes.size() == 1 &&
               (is_char(nodes[0], 0x2322) || is_char(nodes[0], 0x2323));
    }

    static bool is_slash(const NodeList& nodes) {
        return nodes.size() == 1 && is_slash(nodes[0]);
    }

    static bool is_slash(const NodePtr& n) {
        /* \big/ is a sized delimiter, not the bar of a fraction. */
        return is_char(n, '/') &&
               static_cast<const CharNode&>(*n).delimiterCommand.empty();
    }

    /* Replace a lone group by its content when that content matches: such a
     * group only says that the content is not a template. */
    static bool unwrap_group_if(NodeList& nodes, bool (*match)(const NodeList&)) {
        if (nodes.size() != 1 || !nodes[0] || nodes[0]->tag() != Node::kLine)
            return false;
        NodeList& inner = static_cast<LineNode&>(*nodes[0]).children;
        if (!match(inner)) return false;
        NodeList content = std::move(inner);
        nodes = std::move(content);
        return true;
    }

    /* The emitter writes a prime decoration as base^{\prime...}.  Read
     * exactly that shape back as the decoration, so the caret keeps the one
     * slot it had instead of gaining a superscript slot. */
    static NodePtr prime_embellishment(ScriptNode& sc) {
        if (sc.hasSub || !sc.hasSup || !is_primes(sc.sup)) return nullptr;
        auto e = std::make_unique<EmbellNode>();
        e->embellType = sc.sup.size() == 1 ? EM_PRIME
                      : sc.sup.size() == 2 ? EM_DPRIME : EM_TPRIME;
        e->content = std::move(sc.base);
        e->apostrophe = sc.apostrophes > 0;
        return e;
    }

    /* A slashed fraction is written {}^{n}/{}_{d}.  Fold those three siblings
     * into the fraction once they have been read; looking ahead for the
     * denominator would read nested ones again at every level.  {/} in the
     * middle marks scripts the author placed around a slash. */
    static void fold_slashed_fraction(NodeList& out) {
        if (out.size() < 3) return;
        NodePtr& last = out[out.size() - 1];
        NodePtr& bar = out[out.size() - 2];
        NodePtr& first = out[out.size() - 3];
        if (!first || !bar || !last || last->tag() != Node::kScript) return;
        auto& den = static_cast<ScriptNode&>(*last);
        if (!den.base.empty() || !den.hasSub || den.hasSup) return;

        NodeList numer;
        if (first->tag() == Node::kScript) {
            auto& num = static_cast<ScriptNode&>(*first);
            if (!num.base.empty() || num.hasSub || !num.hasSup) return;
            if (unwrap_slash(bar)) return;
            if (!is_slash(bar)) return;
            numer = std::move(num.sup);
        } else if (first->tag() == Node::kEmbell) {
            /* A numerator of primes alone was read as a decoration. */
            auto& prime = static_cast<EmbellNode&>(*first);
            const int count = prime.embellType == EM_PRIME  ? 1
                            : prime.embellType == EM_DPRIME ? 2
                            : prime.embellType == EM_TPRIME ? 3 : 0;
            if (!count || !prime.content.empty()) return;
            if (unwrap_slash(bar)) return;
            if (!is_slash(bar)) return;
            for (int i = 0; i < count; ++i)
                numer.push_back(make_char(TF_SYMBOL, 0x2032));
        } else {
            return;
        }
        auto f = std::make_unique<FracNode>();
        f->slashed = true;
        f->numer = std::move(numer);
        f->denom = std::move(den.sub);
        out.resize(out.size() - 3);
        out.push_back(std::move(f));
    }

    static void unwrap_apostrophe(NodePtr& n) {
        if (n->tag() != Node::kLine) return;
        NodeList& inner = static_cast<LineNode&>(*n).children;
        if (inner.size() != 1 || !is_char(inner[0], '\'')) return;
        NodePtr mark = std::move(inner[0]);
        n = std::move(mark);
    }

    static bool unwrap_slash(NodePtr& bar) {
        if (bar->tag() != Node::kLine) return false;
        NodeList& inner = static_cast<LineNode&>(*bar).children;
        if (!is_slash(inner)) return false;
        NodePtr slash = std::move(inner[0]);
        bar = std::move(slash);
        return true;
    }

    /* Limits on a big operator go in its own slots.  Sums stack their limits
     * above and below by default, integrals set them beside; \limits and
     * \nolimits override that. */
    void attach_limits(Node& n) {
        const bool is_int = (n.tag() == Node::kIntegral);
        bool stacked = !is_int;
        for (;;) {
            skip_space();
            if (eat_command("\\limits"))   { stacked = true;  continue; }
            if (eat_command("\\nolimits")) { stacked = false; continue; }
            char c = peek();
            if (c != '_' && c != '^') break;
            ++p_;
            NodeList arg = parse_arg();
            if (n.tag() == Node::kIntegral) {
                auto& i = static_cast<IntegralNode&>(n);
                if (c == '_') { i.lower = std::move(arg); i.hasLower = true; }
                else          { i.upper = std::move(arg); i.hasUpper = true; }
            } else {
                auto& b = static_cast<BigOpNode&>(n);
                if (c == '_') { b.lower = std::move(arg); b.hasLower = true; }
                else          { b.upper = std::move(arg); b.hasUpper = true; }
            }
        }
        if (is_int) static_cast<IntegralNode&>(n).hasLimits = stacked;
        else        static_cast<BigOpNode&>(n).hasLimits = stacked;
    }

    NodePtr parse_atom() {
        skip_space();
        if (eof()) return nullptr;
        char c = peek();

        /* In text-like arguments TeX turns any run of ordinary source
         * whitespace into one visible word space.  Normal math parsing has
         * already skipped it before reaching this point. */
        if (literalSpaceDepth_ > 0 &&
            (c == ' ' || c == '\t' || c == '\n' || c == '\r')) {
            do { ++p_; }
            while (!eof() &&
                   (peek() == ' ' || peek() == '\t' ||
                    peek() == '\n' || peek() == '\r'));
            return make_char(TF_TEXT, uint32_t(' '), ' ');
        }

        if (c == '{') {
            ++p_;
            auto line = std::make_unique<LineNode>();
            line->children = parse_seq(kBrace);
            skip_space();
            if (peek() == '}') ++p_;
            else if (rejectUnsupported_) error_ = "Unclosed TeX group";
            return line;
        }
        if (c == '}' || c == '&') {
            if (rejectUnsupported_) error_ = "Unexpected TeX delimiter";
            return nullptr;
        }
        if (c == '\\') return parse_command();
        if (c == '_' || c == '^') return nullptr;   /* handled by the caller */

        /* In TeX source a bare tilde is a non-breaking space, not the
         * mathematical relation U+223C.  Preserve the source spelling while
         * giving the canvas and Office Math a real, inkless advance. */
        if (c == '~') {
            ++p_;
            auto space = make_char(TF_SPACE, 0);
            space->latex = "~";
            return space;
        }

        uint32_t cp = read_codepoint();
        if (is_digit(c))  return make_char(TF_NUMBER,   cp, c);
        if (is_letter(c)) return make_char(TF_VARIABLE, cp, c);
        /* Render a binary minus as U+2212, not the keyboard hyphen. */
        if (c == '-')     return make_char(TF_SYMBOL, 0x2212, c);
        if (cp >= 0x80) {
            const int tf = typeface_for_code(cp);
            /* Known mathematical Unicode is normalized to its TeX command.
             * Other Unicode is text, preserving Japanese and supplementary
             * characters in a stable \text{...} group. */
            return make_char(tf == TF_SYMBOL && !is_latex_symbol_codepoint(cp)
                                 ? TF_TEXT : tf,
                             cp);
        }
        return make_char(TF_SYMBOL, cp, c);
    }

    /* ---- commands ------------------------------------------------------- */

    std::unique_ptr<GroupNode> parse_color() {
        auto group = std::make_unique<GroupNode>();
        skip_space();
        if (peek() == '[') {
            ++p_;
            std::string model;
            while (!eof() && peek() != ']') model += s_[p_++];
            if (peek() == ']') ++p_;
            if (model != "named") error_ = "Unsupported colour model: " + model;
        }
        skip_space();
        if (peek() != '{') {
            error_ = "Colour requires a braced name";
            return group;
        }
        ++p_;
        while (!eof() && peek() != '}') group->colorName += s_[p_++];
        if (peek() != '}') error_ = "Unclosed colour name";
        else ++p_;
        group->colorHex = named_color_hex(group->colorName);
        if (group->colorHex.empty())
            error_ = "Unsupported colour name: " + group->colorName;
        return group;
    }

    NodePtr parse_command() {
        size_t save = p_;
        /* A pasted backslash can land immediately before Unicode text.  TeX
         * control words are ASCII, so consume the complete scalar instead of
         * treating its first UTF-8 byte as an escaped character. */
        if (peek() == '\\' &&
            static_cast<unsigned char>(peek(1)) >= 0x80) {
            ++p_;
            uint32_t cp = read_codepoint();
            int tf = typeface_for_code(cp);
            if (tf == TF_SYMBOL && !is_latex_symbol_codepoint(cp)) tf = TF_TEXT;
            return make_char(tf, cp);
        }
        std::string cmd = read_command();
        for (const auto& size : {std::pair<const char*, double>{"\\big", 1.2},
                                {"\\Big", 1.8}, {"\\bigg", 2.4}, {"\\Bigg", 3.0}}) {
            const std::string base = size.first;
            if (cmd != base && cmd != base + "l" && cmd != base + "r" && cmd != base + "m")
                continue;
            const std::string token = read_delimiter();
            auto node = delimiter_char(token);
            if (!node || (fence_selector(token) < 0 && token != "\\lvert" &&
                          token != "\\rvert" && token != "\\vert" &&
                          token != "\\lVert" && token != "\\rVert")) {
                if (rejectUnsupported_) {
                    error_ = "Fixed delimiter command requires a supported delimiter";
                    return nullptr;
                }
                // Interactive partial TeX remains editable: ignore the size
                // command and retain any ordinary token already read.
                return node;
            }
            auto& ch = static_cast<CharNode&>(*node);
            ch.typeface = TF_SYMBOL;
            ch.delimiterScale = size.second;
            ch.delimiterCommand = cmd;
            ch.latex = token;
            return node;
        }
        if (cmd == "\\color") {
            error_ = "Colour switch requires an enclosing sequence/group";
            return nullptr;
        }
        if (cmd == "\\textcolor") {
            auto color = parse_color();
            skip_space();
            if (peek() != '{') error_ = "Textcolor requires a braced body";
            color->children = parse_arg();
            return color;
        }

        /* Explicit spacing.  These used to be discarded, so `a \quad b` came
         * back as `ab`: spacing an author had deliberately written was lost
         * the first time the file was opened and saved. */
        if (cmd == "\\," || cmd == "\\;" || cmd == "\\:" || cmd == "\\!" ||
            cmd == "\\ " || cmd == "\\quad" || cmd == "\\qquad") {
            auto space = make_char(TF_SPACE, 0);
            space->latex = cmd;
            return space;
        }

        /* Layout commands carry neither glyph nor width. */
        if (cmd == "\\displaystyle" || cmd == "\\textstyle" ||
            cmd == "\\limits" || cmd == "\\nolimits" || cmd == "\\left" ||
            cmd == "\\right") {
            if (cmd == "\\left")  { p_ = save; return parse_fence(); }
            if (cmd == "\\right") { p_ = save; return nullptr; }
            return nullptr;
        }

        /* \middle<delim> is a stretching separator inside \left...\right.
         * The tree has no such node, so keep the delimiter itself: an
         * ordinary bar is right for a bra-ket, and far better than the word
         * "middle" that the unknown-command fallback used to print. */
        if (cmd == "\\middle") return delimiter_char(read_delimiter());

        if (cmd == "\\frac" || cmd == "\\dfrac" || cmd == "\\tfrac" ||
            cmd == "\\cfrac") {
            /* \cfrac[l]: the side the numerator is set on, not its content. */
            if (cmd == "\\cfrac") skip_bracket_option();
            auto f = std::make_unique<FracNode>();
            f->numer = parse_arg();
            f->denom = parse_arg();
            f->display = (cmd == "\\dfrac");
            return f;
        }
        if (cmd == "\\sqrt") {
            auto s = std::make_unique<SqrtNode>();
            s->hasIndex = parse_optional(s->index);
            s->content = parse_arg();
            return s;
        }
        if (cmd == "\\binom" || cmd == "\\dbinom" || cmd == "\\tbinom") {
            if (refuse_approximation(cmd)) return nullptr;
            NodeList upper = parse_arg();
            NodeList lower = parse_arg();
            return stacked_pair(std::move(upper), std::move(lower), true);
        }
        if (cmd == "\\substack") {
            if (refuse_approximation(cmd)) return nullptr;
            return parse_substack();
        }
        if (cmd == "\\hspace" || cmd == "\\mspace" || cmd == "\\kern" ||
            cmd == "\\mkern" || cmd == "\\hskip" || cmd == "\\mskip")
            return parse_space(cmd);
        if (const char* arrow = labelled_arrow(cmd)) {
            if (refuse_approximation(cmd)) return nullptr;
            NodeList below;
            const bool labelled = parse_optional(below);
            NodeList above = parse_arg();
            NodePtr node = make_symbol(arrow);
            if (!above.empty()) node = set_over(std::move(node), std::move(above), false);
            if (labelled) node = set_over(std::move(node), std::move(below), true);
            return node;
        }
        if (cmd == "\\bmod") return function_word("mod");
        if (cmd == "\\pmod") {
            auto f = std::make_unique<FenceNode>();
            f->selector = tmPAREN;
            f->content.push_back(function_word("mod"));
            auto space = make_char(TF_SPACE, 0);
            space->latex = "\\,";
            f->content.push_back(std::move(space));
            for (auto& n : parse_arg()) f->content.push_back(std::move(n));
            return f;
        }
        /* What these hold is invisible or a name, never part of the drawing. */
        if (cmd == "\\phantom" || cmd == "\\hphantom" || cmd == "\\vphantom" ||
            cmd == "\\vspace" || cmd == "\\ref" || cmd == "\\eqref" ||
            cmd == "\\cite") {
            if (refuse_approximation(cmd)) return nullptr;
            skip_star();
            (void)parse_arg();
            return ignore_command(cmd);
        }
        if (cmd == "\\ensuremath") {
            (void)refuse_approximation(cmd);
            return nullptr;
        }
        if (cmd == "\\begin") return parse_environment();

        /* Document metadata controls do not draw mathematical content.  A
         * paper equation pasted with these commands must not display the
         * words "label" or "nonumber" on the canvas. */
        if (cmd == "\\label" || cmd == "\\tag") {
            skip_space();
            if (cmd == "\\tag" && peek() == '*') ++p_;
            (void)parse_arg();
            return ignore_command(cmd);
        }
        if (cmd == "\\nonumber" || cmd == "\\notag") return nullptr;

        /* \lim takes its condition underneath in display style, so it is its
         * own node; parse_atom_with_scripts pulls the following _{...} into
         * that node rather than making an ordinary subscript beside it. */
        if (cmd == "\\lim") return std::make_unique<LimNode>();

        if (int sel = big_op_selector(cmd), isint = integral_selector(cmd);
            sel >= 0 || isint >= 0) {
            if (isint >= 0) {
                auto i = std::make_unique<IntegralNode>();
                i->selector = isint;
                return i;
            }
            auto b = std::make_unique<BigOpNode>();
            b->selector = sel;
            return b;
        }

        if (int em = accent_code(cmd); em >= 0) {
            auto e = std::make_unique<EmbellNode>();
            e->embellType = static_cast<Embellishment>(em);
            e->content = parse_arg();
            return e;
        }
        if (cmd == "\\overline" || cmd == "\\underline") {
            auto d = std::make_unique<DecorationNode>();
            d->selector = (cmd == "\\overline") ? tmOBAR : tmUBAR;
            d->content = parse_arg();
            return d;
        }
        if (cmd == "\\overrightarrow" || cmd == "\\overleftarrow" ||
            cmd == "\\overleftrightarrow") {
            auto d = std::make_unique<DecorationNode>();
            d->selector = (cmd == "\\overrightarrow") ? tmRARROW
                        : (cmd == "\\overleftarrow")  ? tmLARROW : tmBARROW;
            d->content = parse_arg();
            return d;
        }
        /* Horizontal braces.  The emitter has always written these, but
         * nothing ever read them back, so a horizontal brace saved and
         * reopened returned as the literal text "overbrace".  TeX labels the
         * brace on its own side: \overbrace{x}^{n}, \underbrace{x}_{n}. */
        if (cmd == "\\overbrace" || cmd == "\\underbrace") {
            const bool over = (cmd == "\\overbrace");
            auto b = std::make_unique<BraceDecoNode>();
            b->selector = over ? tmUHBRACE : tmLHBRACE;
            b->content = parse_arg();
            skip_space();
            if (peek() == (over ? '^' : '_')) { ++p_; b->label = parse_arg(); }
            return b;
        }
        /* The strike-through embellishment emits \cancel; with no reader it
         * came back as the text "cancel" followed by its own content. */
        if (cmd == "\\cancel") {
            if (rejectUnsupported_) {
                error_ = "Unsupported OOXML decoration: cancel";
                return nullptr;
            }
            auto e = std::make_unique<EmbellNode>();
            e->embellType = EM_MBAR;
            e->content = parse_arg();
            return e;
        }
        if (cmd == "\\overset" || cmd == "\\underset" || cmd == "\\stackrel") {
            auto o = std::make_unique<OversetNode>();
            o->under = (cmd == "\\underset");
            o->over = parse_arg();
            o->base = parse_arg();
            /* The frown and smile decorations are written as an \overset
             * of that one symbol; read them back as the decoration.  Doubled
             * braces mark an \overset the author filled with the symbol. */
            if (!o->under && !unwrap_group_if(o->over, is_arc) &&
                is_arc(o->over)) {
                auto e = std::make_unique<EmbellNode>();
                e->embellType = is_char(o->over[0], 0x2322) ? EM_FROWN : EM_SMILE;
                e->content = std::move(o->base);
                return e;
            }
            return o;
        }

        if (cmd == "\\text" || cmd == "\\textrm" || cmd == "\\mbox" ||
            cmd == "\\hbox" || cmd == "\\textnormal")
            return styled_group(TF_TEXT);
        if (cmd == "\\mathrm")
            return styled_group(TF_ROMAN);
        if (cmd == "\\textbackslash") return make_char(TF_TEXT, '\\', '\\');
        if (cmd == "\\textasciicircum") return make_char(TF_TEXT, '^', '^');
        if (cmd == "\\textasciitilde") return make_char(TF_TEXT, '~', '~');
        if (cmd == "\\operatorname") {
            /* The star sets limits below the name, which has no node. */
            skip_space();
            if (peek() == '*') {
                ++p_;
                ignore_command("\\operatorname*");
            }
            return styled_group(TF_FUNCTION);
        }
        if (cmd == "\\mathord")
            if (NodePtr sign = operator_sign()) return sign;
        if (cmd == "\\mathbf")
            return styled_group(TF_VECTOR);
        if (cmd == "\\bm" || cmd == "\\boldsymbol")
            return styled_group(TF_BOLD_SYMBOL);
        if (cmd == "\\mathit")
            return styled_group(TF_MATH_ITALIC);
        if (cmd == "\\mathsf")
            return styled_group(TF_MATH_SANS);
        if (cmd == "\\mathtt")
            return styled_group(TF_MATH_MONO);
        if (cmd == "\\mathcal")
            return styled_group(TF_MATH_SCRIPT);
        if (cmd == "\\mathbb")
            return styled_group(TF_MATH_DOUBLE);
        if (cmd == "\\mathfrak")
            return styled_group(TF_MATH_FRAKTUR);
        if (cmd == "\\mathnormal") {
            auto line = std::make_unique<LineNode>();
            line->children = parse_arg();
            return line;
        }

        /* Musical accidentals are also the standard differential-geometry
         * flat/sharp operators.  They are used inside the shared native/Web
         * geometry palette as ^{\\flat} and ^{\\sharp}.  Treating every
         * otherwise-unknown control word as invisible must not make these
         * two supported palette entries disappear. */
        if (cmd == "\\flat" || cmd == "\\sharp") {
            const uint32_t code = cmd == "\\flat" ? 0x266D : 0x266F;
            auto ch = make_char(TF_SYMBOL, code);
            ch->latex = cmd;
            return ch;
        }

        /* Named glyphs win over operator names.  \div is the division sign,
         * not the word "div"; the same holds for \Re and \Im.  Keeping the
         * command in `latex` is what lets the emitter write back exactly
         * what was read instead of guessing from the code point. */
        /* \not applied to a relation is one negated character, and it is how
         * LaTeX spells the ones that have no command of their own.  Fold the
         * pair here so \not\subset comes back as U+2284 rather than as a
         * combining mark followed by a subset sign. */
        if (cmd == "\\not") {
            const size_t afterNot = p_;
            skip_space();
            if (peek() == '\\') {
                const std::string relation = read_command();
                if (latex_symbol_codepoint(cmd + relation) >= 0) {
                    const int code = latex_symbol_codepoint(cmd + relation);
                    auto ch = make_char(typeface_for_code(uint32_t(code)),
                                        uint32_t(code));
                    ch->latex = cmd + relation;
                    return ch;
                }
            }
            p_ = afterNot;
        }

        /* \| is TeX's short spelling of \Vert; canonicalise so the double bar
         * survives instead of decaying to a single one. */
        // Normalize short relation aliases to the established saved spelling.
        const std::string named = cmd == "\\|" ? "\\Vert"
            : cmd == "\\le" ? "\\leq" : cmd == "\\ge" ? "\\geq"
            : cmd == "\\ne" ? "\\neq" : cmd;
        int code = latex_symbol_codepoint(named);
        if (code >= 0) {
            auto ch = make_char(typeface_for_code(uint32_t(code)), uint32_t(code));
            ch->latex = named;
            return ch;
        }

        /* \sin, \log, ... -- upright, no braces. */
        if (cmd.size() > 1 && is_function_name(cmd.substr(1)))
            return function_word(cmd.substr(1));

        /* Escaped literals: \{ \} \% \& \$ \# \_ */
        if (cmd.size() == 2 && !is_letter(cmd[1])) {
            if (cmd[1] == '-') return make_char(TF_SYMBOL, 0x2212, '-');
            return make_char(TF_SYMBOL, uint32_t(uint8_t(cmd[1])), cmd[1]);
        }

        if (rejectUnsupported_) error_ = "Unsupported TeX command: " + cmd;
        /* Unknown control words are not prose.  Rendering their names as
         * letters silently invents mathematical content (`\\foo{x}` became
         * "foox").  Ignore the unsupported operator itself; any following
         * braced argument remains in the input stream and is still editable. */
        return ignore_command(cmd);
    }

    static NodePtr function_word(const std::string& name) {
        auto line = std::make_unique<LineNode>();
        for (const char c : name)
            line->children.push_back(
                make_char(TF_FUNCTION, uint32_t(uint8_t(c)), c));
        return line;
    }

    static NodePtr make_symbol(const char* cmd) {
        const uint32_t code = uint32_t(latex_symbol_codepoint(cmd));
        auto ch = make_char(typeface_for_code(code), code);
        ch->latex = cmd;
        return ch;
    }

    static NodePtr set_over(NodePtr base, NodeList label, bool under) {
        auto o = std::make_unique<OversetNode>();
        o->under = under;
        o->over = std::move(label);
        o->base.push_back(std::move(base));
        return o;
    }

    /* The plain arrow of an extensible one, whose label goes above or below. */
    static const char* labelled_arrow(const std::string& cmd) {
        if (cmd == "\\xrightarrow") return "\\rightarrow";
        if (cmd == "\\xleftarrow") return "\\leftarrow";
        if (cmd == "\\xleftrightarrow") return "\\leftrightarrow";
        if (cmd == "\\xRightarrow") return "\\Rightarrow";
        if (cmd == "\\xLeftarrow") return "\\Leftarrow";
        if (cmd == "\\xLeftrightarrow") return "\\Leftrightarrow";
        if (cmd == "\\xmapsto") return "\\mapsto";
        return nullptr;
    }

    void skip_star() {
        skip_space();
        if (peek() == '*') ++p_;
    }

    /* A one-letter position option such as [t].  Where the environment has a
     * column setting after it, that setting tells it from content.  Elsewhere
     * only the line of the command counts: on the next line the editor saves
     * a cell that starts with a bracket. */
    void skip_position_option(const char* letters, bool settingFollows = false) {
        const size_t save = p_;
        const auto blank = [this, settingFollows] {
            if (settingFollows) skip_space();
            else while (peek() == ' ' || peek() == '\t') ++p_;
        };
        blank();
        if (peek() == '[') {
            ++p_;
            blank();
            if (!eof() && std::strchr(letters, peek())) {
                ++p_;
                blank();
                if (peek() == ']') { ++p_; return; }
            }
        }
        p_ = save;
    }

    /* \cfrac[l]: in TeX a bracket here is always the option. */
    void skip_bracket_option() {
        const size_t save = p_;
        skip_space();
        if (peek() == '[') {
            for (size_t at = p_; at < s_.size(); at = tex_next(s_, at))
                if (s_[at] == ']') { p_ = at + 1; return; }
        }
        p_ = save;
    }

    /* The setting of an environment: {cc}, or one letter or digit without
     * braces, as in \begin{array}c. */
    void skip_environment_setting() {
        skip_space();
        if (is_letter(peek()) || is_digit(peek())) ++p_;
        else skip_braced_setting();
    }

    /* A braced argument that is a setting, e.g. the columns of an array. */
    void skip_braced_setting() {
        skip_space();
        if (peek() != '{') return;
        int depth = 0;
        while (!eof()) {
            const size_t at = p_;
            p_ = std::min(tex_next(s_, p_), s_.size());
            if (s_[at] == '{') ++depth;
            if (s_[at] == '}' && --depth == 0) return;
        }
    }

    /* A register that holds a length, \jot or \topskip.  TeX and its packages
     * have many, and their names end alike.  Any other command, as in
     * \\[\alpha], is part of the equation. */
    static bool is_length_register(const std::string& cmd) {
        static const char* kNames[] = {"\\jot", "\\hsize", "\\vsize",
                                       "\\unitlength", "\\mathsurround",
                                       "\\nulldelimiterspace"};
        for (const char* name : kNames)
            if (cmd == name) return true;
        static const char* kEndings[] = {"skip", "sep", "width", "height",
                                         "depth", "amount", "indent", "margin"};
        for (const std::string ending : kEndings)
            if (cmd.size() > ending.size() + 1 &&
                cmd.compare(cmd.size() - ending.size(), ending.size(),
                            ending) == 0) return true;
        return false;
    }

    /* The next letters, whatever their case, if they spell `word`. */
    bool eat_word(const char* word) {
        const size_t n = std::strlen(word);
        for (size_t i = 0; i < n; ++i)
            if ((peek(i) | 0x20) != word[i]) return false;
        p_ += n;
        return true;
    }

    /* A TeX length: -1.5em, 3 PT, 18mu, 0.5\baselineskip.  Empty, with
     * nothing consumed, when the text is no length.  With `glue` the stretch
     * that may follow, plus 2pt minus 1fil, is read past. */
    std::string read_length(bool glue) {
        const size_t save = p_;
        std::string out;
        skip_space();
        bool negative = false;
        while (peek() == '-' || peek() == '+') {
            if (peek() == '-') negative = !negative;
            ++p_;
            skip_space();
        }
        if (negative) out += '-';
        bool digits = false;
        while (is_digit(peek()) || peek() == '.' || peek() == ',') {
            digits |= is_digit(peek());
            out += peek() == ',' ? '.' : peek();
            ++p_;
        }
        skip_space();
        static const char* kUnits[] = {"em", "ex", "mu", "pt", "bp", "mm",
                                       "cm", "in", "pc", "dd", "cc", "sp"};
        bool found = false;
        if (peek() == '\\' && is_letter(peek(1))) {
            const std::string name = read_command();
            found = is_length_register(name);
            out += name;
        } else if (digits) {
            if (eat_word("true")) skip_space();
            for (const char* unit : kUnits)
                if (!found && eat_word(unit)) { out += unit; found = true; }
        }
        if (!found) { p_ = save; return {}; }
        while (glue) {
            const size_t end = p_;
            skip_space();
            if (!eat_word("plus") && !eat_word("minus")) { p_ = end; break; }
            if (!read_length(false).empty()) continue;
            skip_space();
            while (is_digit(peek()) || peek() == '.' || peek() == ',' ||
                   peek() == '-' || peek() == '+' || peek() == ' ') ++p_;
            if (!eat_word("fil")) { p_ = end; break; }
            while (eat_word("l")) {}
        }
        return out;
    }

    /* \hspace{1cm}, \mspace{3mu}, \kern 2pt: one space of that width. */
    NodePtr parse_space(const std::string& cmd) {
        const bool braced = cmd == "\\hspace" || cmd == "\\mspace";
        if (cmd == "\\hspace") skip_star();
        if (braced) skip_space();
        const size_t start = p_;
        if (braced && peek() == '{') ++p_;
        std::string length = read_length(cmd != "\\kern" && cmd != "\\mkern");
        if (braced && !length.empty() && s_[start] == '{') {
            /* What is left inside the braces is setting too, never content. */
            skip_space();
            if (peek() == '}') ++p_;
            else length.clear();
        }
        if (length.empty() || length.find('\\') != std::string::npos) {
            /* A width that depends on the page has no meaning here. */
            if (refuse_approximation(cmd)) return nullptr;
            if (length.empty()) { p_ = start; if (braced) skip_braced_setting(); }
            return ignore_command(cmd);
        }
        auto space = make_char(TF_SPACE, 0);
        space->latex = (length.compare(length.size() - 2, 2, "mu") == 0
                            ? "\\mspace{" : "\\hspace{") + length + "}";
        return space;
    }

    /* \\ with its optional star and extra row distance, \\*[3pt].  Only a
     * length on the same line is one: \\ [x] starts a row with a bracket. */
    void eat_row_break() {
        p_ += 2;
        if (peek() == '*') ++p_;
        const size_t save = p_;
        while (peek() == ' ' || peek() == '\t') ++p_;
        if (peek() == '[') {
            ++p_;
            if (!read_length(true).empty()) {
                skip_space();
                if (peek() == ']') { ++p_; return; }
            }
            /* A distance TeX works out: \fill, \dimexpr 1pt+2pt\relax. */
            while (is_digit(peek()) || peek() == '.' || peek() == '-' ||
                   peek() == '+' || peek() == ' ') ++p_;
            const std::string cmd = peek_command();
            for (const char* name : {"\\fill", "\\stretch", "\\dimexpr",
                                     "\\glueexpr", "\\dimen", "\\skip"})
                if (cmd == name) {
                    p_ = save;
                    skip_bracket_option();
                    return;
                }
        }
        p_ = save;
    }

    NodePtr parse_substack() {
        skip_space();
        if (peek() != '{') return nullptr;
        ++p_;
        auto m = std::make_unique<MatrixNode>();
        m->cols = 1;
        for (;;) {
            auto line = std::make_unique<LineNode>();
            line->children = parse_seq(kCell);
            m->elements.push_back(std::move(line));
            ++m->rows;
            skip_space();
            if (peek() == '\\' && peek(1) == '\\') { eat_row_break(); continue; }
            if (peek() == '}') { ++p_; break; }
            if (eof() || peek_command() == "\\end") break;
            if (peek() == '\\') read_command(); else ++p_;
        }
        return m;
    }

    /* A braced group whose characters all take one typeface. */
    NodePtr styled_group(int typeface) {
        NodeList inner;
        const bool preserveSpaces =
            typeface == TF_TEXT || typeface == TF_FUNCTION;
        if (preserveSpaces) {
            /* The delimiter after a control word is syntax, but whitespace
             * inside its braces is content.  Disable ordinary math-space
             * skipping only after the opening brace has been consumed. */
            skip_space();
            if (peek() == '{') {
                ++p_;
                ++literalSpaceDepth_;
                inner = parse_seq(kBrace);
                --literalSpaceDepth_;
                if (peek() == '}') ++p_;
                drop_sign_terminators(inner);
            } else {
                inner = parse_arg();
            }
        } else {
            inner = parse_arg();
        }
        if (typeface != TF_TEXT)
            for (auto& n : inner) unwrap_text_sign(n);
        retype(inner, typeface);
        auto line = std::make_unique<LineNode>();
        line->children = std::move(inner);
        return line;
    }

    /* The {} that ends \textasciicircum{} in a text argument is spelling, not
     * an empty group that would split the text around it.  Only a group that
     * stands there on its own is dropped; the empty base of a script is not. */
    static void drop_sign_terminators(NodeList& list) {
        size_t kept = 0;
        for (size_t i = 0; i < list.size(); ++i) {
            const bool afterSign = kept > 0 &&
                (is_char(list[kept - 1], '\\') ||
                 is_char(list[kept - 1], '^') || is_char(list[kept - 1], '~'));
            if (afterSign && list[i] && list[i]->tag() == Node::kLine &&
                static_cast<LineNode&>(*list[i]).children.empty())
                continue;
            if (kept != i) list[kept] = std::move(list[i]);
            ++kept;
        }
        list.resize(kept);
    }

    /* \text{\textasciicircum} or \text{\'e} inside a math alphabet or a
     * function name is how that one styled character is spelled; the \text is
     * no group the author made. */
    static void unwrap_text_sign(NodePtr& n) {
        if (!n || n->tag() != Node::kLine) return;
        NodeList& inner = static_cast<LineNode&>(*n).children;
        if (inner.size() != 1 || !inner[0] || inner[0]->tag() != Node::kChar)
            return;
        const auto& ch = static_cast<const CharNode&>(*inner[0]);
        const bool spelled = ch.typeface == TF_MATH_DOUBLE
            ? double_struck_code(ch.charCode) != 0
            : ch.typeface == TF_TEXT &&
              (ch.charCode == '^' || ch.charCode == '~' ||
               ch.charCode == '\\' ||
               (ch.charCode >= 0xA1 && ch.charCode < 0x250));
        if (!spelled || !ch.embells.empty()) return;
        NodePtr sign = std::move(inner[0]);
        n = std::move(sign);
    }

    /* \mathbf{\mathbb{R}} is the double-struck R, in TeX as in the editor,
     * which saves its styled sign that way. */
    static uint32_t double_struck_code(uint32_t letter) {
        switch (letter) {
        case 'C': return 0x2102;
        case 'H': return 0x210D;
        case 'N': return 0x2115;
        case 'P': return 0x2119;
        case 'Q': return 0x211A;
        case 'R': return 0x211D;
        case 'Z': return 0x2124;
        default: return 0;
        }
    }

    /* \mathord{\int} is the sign by itself, without limits or a body. */
    NodePtr operator_sign() {
        const size_t start = p_;
        skip_space();
        if (peek() == '{') {
            ++p_;
            skip_space();
            for (const uint32_t code : {0x222Fu, 0x2230u}) {
                const std::string drawn = drawn_operator_sign(code);
                /* Without its "\\mathord{", which has been read. */
                const std::string rest = drawn.substr(9);
                if (s_.compare(p_, rest.size(), rest)) continue;
                p_ += rest.size();
                auto ch = make_char(TF_SYMBOL, code);
                ch->latex = drawn;
                return ch;
            }
            if (peek() == '\\') {
                const std::string name = read_command();
                skip_space();
                const uint32_t code = operator_code(name);
                if (code && peek() == '}') {
                    ++p_;
                    auto ch = make_char(TF_SYMBOL, code);
                    ch->latex = "\\mathord{" + name + "}";
                    return ch;
                }
            }
        }
        p_ = start;
        return nullptr;
    }

    static void retype(NodeList& list, int typeface) {
        for (auto& n : list) {
            if (!n) continue;
            if (n->tag() == Node::kChar) {
                auto& ch = static_cast<CharNode&>(*n);
                /* Explicit TeX spaces retain their width/non-breaking
                 * semantics and split the surrounding text run. */
                if (ch.typeface == TF_MATH_DOUBLE && typeface != TF_TEXT &&
                    typeface != TF_MATH_DOUBLE &&
                    double_struck_code(ch.charCode))
                    ch.charCode = double_struck_code(ch.charCode);
                if (ch.typeface != TF_SPACE) ch.typeface = typeface;
                ch.automaticFunction = false;
            } else {
                for (NodeList* slot : node_slots(*n))
                    if (slot) retype(*slot, typeface);
            }
        }
    }

    static int accent_code(const std::string& cmd) {
        if (cmd == "\\hat" || cmd == "\\widehat")   return EM_HAT;
        if (cmd == "\\tilde" || cmd == "\\widetilde") return EM_TILDE;
        if (cmd == "\\dot")   return EM_DOT;
        if (cmd == "\\ddot")  return EM_DDOT;
        if (cmd == "\\dddot") return EM_TDOT;
        if (cmd == "\\vec")   return EM_RARROW;
        if (cmd == "\\bar")   return EM_OBAR;
        return -1;
    }

    static int integral_selector(const std::string& cmd) {
        if (cmd == "\\int")    return tmSINT;
        if (cmd == "\\iint")   return tmDINT;
        if (cmd == "\\iiint")  return tmTINT;
        if (cmd == "\\oint")   return tmSSINT;
        if (cmd == "\\oiint")  return tmDSINT;
        if (cmd == "\\oiiint") return tmTSINT;
        return -1;
    }

    static int big_op_selector(const std::string& cmd) {
        if (cmd == "\\sum")     return tmSUM;
        if (cmd == "\\prod")    return tmPROD;
        if (cmd == "\\coprod")  return tmCOPROD;
        if (cmd == "\\bigcup")  return tmUNION;
        if (cmd == "\\bigcap")  return tmINTER;
        return -1;
    }

    /* ---- fences --------------------------------------------------------- */

    /* Read the delimiter token after \left or \right. */
    std::string read_delimiter() {
        skip_space();
        if (eof()) return ".";
        if (peek() == '\\') return read_command();
        char c = s_[p_++];
        return std::string(1, c);
    }

    /* A separator that reads as a bra-ket bar rather than as a glyph in its
     * own right. */
    static bool is_braket_bar(const std::string& tok) {
        return tok == "|" || tok == "\\vert" || tok == "\\mid";
    }
    static bool is_angle(const std::string& tok) {
        return tok == "\\langle" || tok == "\\rangle";
    }

    NodePtr parse_fence() {
        eat_command("\\left");
        const std::string open = read_delimiter();
        auto f = std::make_unique<FenceNode>();

        /* Collect the \middle-separated segments of the body.  Almost every
         * fence has exactly one. */
        std::vector<NodeList> parts;
        std::vector<std::string> separators;
        parts.push_back(parse_seq(kFenceBody));
        while (peek_command() == "\\middle") {
            eat_command("\\middle");
            separators.push_back(read_delimiter());
            parts.push_back(parse_seq(kFenceBody));
        }

        std::string close = ".";
        if (eat_command("\\right")) close = read_delimiter();
        else if (rejectUnsupported_) error_ = "Unclosed TeX fence";

        /* \left\langle a \middle| b \right\rangle is a bra-ket, and the tree
         * has a node for it whose bar stretches to the taller side. */
        if (parts.size() == 2 && is_angle(open) && is_angle(close) &&
            is_braket_bar(separators.front())) {
            auto dirac = std::make_unique<DiracNode>();
            dirac->bra = std::move(parts[0]);
            dirac->ket = std::move(parts[1]);
            return dirac;
        }

        /* Any other separator keeps its delimiter inline.  That loses the
         * stretching, but it is the glyph the author asked for. */
        f->content = std::move(parts[0]);
        for (size_t i = 0; i + 1 < parts.size(); ++i) {
            if (NodePtr sep = delimiter_char(separators[i]))
                f->content.push_back(std::move(sep));
            for (auto& n : parts[i + 1])
                if (n) f->content.push_back(std::move(n));
        }

        const bool hasOpen = open != ".";
        const bool hasClose = close != ".";
        const int openSelector = fence_selector(open);
        const int closeSelector = fence_selector(close);

        /* \left. x \right. is a sizing group with no visible delimiter.  It
         * has no fence to draw, so hand back the content rather than the
         * parentheses the old tmPAREN fallback invented. */
        if (!hasOpen && !hasClose) {
            auto line = std::make_unique<LineNode>();
            line->children = std::move(f->content);
            return line;
        }

        if (!hasOpen) {                     /* variation 2: right only */
            f->variation = 2;
            f->selector = closeSelector >= 0 ? closeSelector : tmPAREN;
            return f;
        }
        f->selector = openSelector >= 0 ? openSelector : tmPAREN;
        if (!hasClose) {                    /* variation 1: left only */
            f->variation = 1;
            return f;
        }
        /* Both sides visible.  A mismatched closing delimiter is meaningful --
         * \left( x \right] is a half-open interval -- so record it instead of
         * mirroring the opening one. */
        const int right = closeSelector >= 0 ? closeSelector : tmPAREN;
        if (right != f->selector) f->rightSelector = right;
        return f;
    }

    /* ---- environments --------------------------------------------------- */

    std::string read_env_name() {
        skip_space();
        std::string name;
        if (peek() != '{') return name;
        ++p_;
        while (!eof() && peek() != '}') name += s_[p_++];
        if (peek() == '}') ++p_;
        return name;
    }

    NodePtr parse_environment() {
        const std::string written = read_env_name();
        /* Star forms and the names below differ in numbering, size or column
         * placing, none of which the tree records. */
        std::string env = written;
        if (!env.empty() && env.back() == '*') env.pop_back();
        if (env == "array" || env == "subarray") {
            if (rejectUnsupported_)
                error_ = "Unsupported TeX environment: " + written;
            skip_position_option("tcb", true);
            skip_environment_setting();
            env = "matrix";
        } else if (env == "alignat" || env == "alignedat" ||
                   env == "xalignat") {
            skip_position_option("tcb", true);
            skip_environment_setting();
            env = "aligned";
        } else if (env == "aligned" || env == "gathered") {
            skip_position_option("tcb");
        } else if (env.size() >= 6 && written.back() == '*' &&
                   env.compare(env.size() - 6, 6, "matrix") == 0) {
            if (rejectUnsupported_)
                error_ = "Unsupported TeX environment: " + written;
            skip_position_option("lcr");
        } else if (env == "flalign") {
            env = "aligned";
        } else if (env == "smallmatrix") {
            env = "matrix";
        } else if (env == "dcases") {
            env = "cases";
        } else if (env == "drcases") {
            env = "rcases";
        }

        int fence = -1;
        if (env == "pmatrix") fence = tmPAREN;
        else if (env == "bmatrix") fence = tmBRACK;
        else if (env == "Bmatrix") fence = tmBRACE;
        else if (env == "vmatrix") fence = tmBAR;
        else if (env == "Vmatrix") fence = tmDBAR;

        /* cases is a left brace around a table, and its second column is the
         * condition.  Flattening the row into one line silently merged
         * "x" and "x > 0", so it goes through the matrix path. */
        const bool is_cases = (env == "cases");
        const bool is_rcases = (env == "rcases");
        if (is_cases || is_rcases) fence = tmBRACE;

        const bool is_equation =
            (env == "equation" || env == "displaymath" || env == "math");
        const bool is_aligned =
            (env == "aligned" || env == "align" || env == "split" ||
             env == "eqnarray");
        const bool is_matrix =
            (env == "matrix" || fence >= 0 || is_aligned || is_cases);
        std::vector<std::vector<NodeList>> rows;
        rows.emplace_back();
        bool cellExpectedAfterAmpersand = false;
        bool closed = false;

        for (;;) {
            skip_space();
            if (eof()) break;
            if (peek_command() == "\\end") {
                if (cellExpectedAfterAmpersand)
                    rows.back().emplace_back();
                eat_command("\\end");
                if (read_env_name() != written && rejectUnsupported_)
                    error_ = "Mismatched TeX environment";
                closed = true;
                break;
            }

            NodeList cell = parse_seq(kCell);
            /* The emitter writes {} for an empty final row so TeX keeps the
             * row; it marks the row, it is not a group inside the cell. */
            if (cell.size() == 1 && cell[0] && cell[0]->tag() == Node::kLine &&
                static_cast<LineNode&>(*cell[0]).children.empty())
                cell.clear();
            rows.back().push_back(std::move(cell));
            cellExpectedAfterAmpersand = false;

            skip_space();
            if (peek() == '&') {
                ++p_;
                cellExpectedAfterAmpersand = true;
                continue;
            }
            if (peek() == '\\' && peek(1) == '\\') {
                eat_row_break();
                rows.emplace_back();
                continue;
            }
            if (peek_command() == "\\end") {
                eat_command("\\end");
                if (read_env_name() != written && rejectUnsupported_)
                    error_ = "Mismatched TeX environment";
                closed = true;
                break;
            }
            if (eof()) break;
            ++p_;                                   /* never spin */
        }
        while (!rows.empty() && rows.back().empty()) rows.pop_back();
        if (rejectUnsupported_ && !closed) error_ = "Unclosed TeX environment";

        size_t cols = 0;
        for (const auto& r : rows) cols = std::max(cols, r.size());

        if (is_equation) {
            auto line = std::make_unique<LineNode>();
            for (auto& row : rows)
                for (auto& cell : row)
                    for (auto& node : cell)
                        if (node) line->children.push_back(std::move(node));
            return line;
        }

        if (is_matrix) {
            auto m = std::make_unique<MatrixNode>();
            m->rows = int(rows.size());
            m->cols = int(cols);
            m->layoutKind = is_aligned ? MatrixNode::kAlignedLayout
                          : is_cases   ? MatrixNode::kCasesLayout
                                       : MatrixNode::kMatrixLayout;
            for (auto& r : rows) {
                for (size_t c = 0; c < cols; ++c) {
                    auto cell = std::make_unique<LineNode>();
                    if (c < r.size()) cell->children = std::move(r[c]);
                    m->elements.push_back(std::move(cell));
                }
            }
            if (fence < 0) return m;
            auto f = std::make_unique<FenceNode>();
            f->selector = fence;
            /* cases opens a brace and never closes it.  rcases only closes
             * one; its rows are a plain matrix, because the cases layout is
             * saved as `cases`, which brings the opening brace along. */
            if (is_cases) f->variation = 1;
            if (is_rcases) f->variation = 2;
            f->content.push_back(std::move(m));
            return f;
        }

        if (env != "gather" && env != "gathered" && env != "multline") {
            if (rejectUnsupported_)
                error_ = "Unsupported TeX environment: " + written;
            ignore_command("\\begin{" + written + "}");
        }
        /* gather/gather* and unknown environments -- one stacked line per
         * row.  Unknown wrappers are discarded rather than printed. */
        auto pile = std::make_unique<PileNode>();
        pile->ncols = int(cols);
        for (auto& r : rows) {
            auto line = std::make_unique<LineNode>();
            for (auto& cell : r)
                for (auto& n : cell) line->children.push_back(std::move(n));
            pile->lines.push_back(std::move(line));
        }
        return pile;
    }
};

/* Strip $...$, $$...$$, \(..\), \[..\] wrappers. */
std::string strip_delimiters(const std::string& in) {
    std::string s = trim_tex(in);

    auto strip = [&s](const char* open, const char* close) {
        size_t no = strlen(open), nc = strlen(close);
        if (s.size() >= no + nc && s.compare(0, no, open) == 0 &&
            s.compare(s.size() - nc, nc, close) == 0)
            s = s.substr(no, s.size() - no - nc);
    };
    strip("$$", "$$");
    strip("\\[", "\\]");
    strip("\\(", "\\)");
    strip("$", "$");
    return s;
}

/* A bare TeX fragment such as `a\\\\b` is the natural source-pane spelling
 * of two equation rows.  At top level the parser previously treated the token
 * as a visible backslash command, even though the same token already means a
 * row break inside aligned/matrix/cases.  Detect only a genuinely top-level
 * separator: braces and environments keep their own row semantics. */
bool has_top_level_row_break(const std::string& source) {
    int braces = 0;
    int environments = 0;
    for (size_t i = 0; i < source.size();) {
        if (source.compare(i, 7, "\\begin{") == 0 ||
            source.compare(i, 5, "\\end{") == 0) {
            const bool opening = source.compare(i, 7, "\\begin{") == 0;
            const size_t tokenSize = opening ? 7 : 5;
            const size_t close = source.find('}', i + tokenSize);
            if (close == std::string::npos) break;
            if (opening)
                ++environments;
            else
                environments = std::max(0, environments - 1);
            i = close + 1;
            continue;
        }
        if (source[i] == '%') {
            i = tex_comment_end(source, i);
            continue;
        }
        if (source[i] == '{') {
            ++braces;
            ++i;
            continue;
        }
        if (source[i] == '}') {
            braces = std::max(0, braces - 1);
            ++i;
            continue;
        }
        if (source[i] == '\\' && i + 1 < source.size() &&
            source[i + 1] == '\\') {
            if (braces == 0 && environments == 0) return true;
            i += 2;
            continue;
        }
        if (source[i] == '\\' && i + 1 < source.size()) {
            /* An escaped brace is data, not group structure.  Other commands
             * can be skipped one character at a time without hiding `\\\\`. */
            if (source[i + 1] == '{' || source[i + 1] == '}') {
                i += 2;
                continue;
            }
        }
        ++i;
    }
    return false;
}

/* Drop the control characters of a damaged paste.  One that ended a command
 * or stood after a backslash leaves a space, so the letters after it do not
 * become part of a command. */
std::string without_controls(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    enum { kPlain, kSlash, kWord } state = kPlain;
    for (const char c : in) {
        if (is_forbidden_control(static_cast<unsigned char>(c))) {
            if (state != kPlain) out += ' ';
            state = kPlain;
            continue;
        }
        out += c;
        if (state == kSlash) state = is_letter(c) ? kWord : kPlain;
        else if (c == '\\') state = kSlash;
        else if (state == kWord && !is_letter(c)) state = kPlain;
    }
    return out;
}

}  // namespace

std::unique_ptr<LineNode> parse_latex(const std::string& latex,
                                      bool* depthExceeded, std::string* error,
                                      bool rejectUnsupported,
                                      std::vector<std::string>* ignored) {
    if (ignored) ignored->clear();
    std::string source = strip_delimiters(without_controls(latex));
    if (rejectUnsupported) {
        int braces = 0;
        for (size_t i = 0; i < source.size(); i = tex_next(source, i)) {
            if (source[i] == '{') ++braces;
            if (source[i] == '}' && --braces < 0) break;
        }
        if (braces != 0) {
            if (error) *error = "Unbalanced TeX braces";
            if (depthExceeded) *depthExceeded = false;
            return nullptr;
        }
    }
    if (has_top_level_row_break(source))
        source = "\\begin{aligned}" + source + "\\end{aligned}";
    TexParser p(std::move(source), rejectUnsupported);
    std::unique_ptr<LineNode> root = p.parse();
    const bool exceeded = p.depth_exceeded() ||
                          list_nesting(root->children) > kMaxNestingDepth;
    if (depthExceeded) *depthExceeded = exceeded;
    if (ignored) *ignored = p.ignored();
    if (exceeded) {
        /* Part of an equation is not the equation; nobody gets it. */
        if (error) *error = "maximum-nesting-depth";
        return nullptr;
    }
    if (error) *error = p.error();
    if (!p.error().empty()) return nullptr;
    return root;
}

}  // namespace eqnedit
