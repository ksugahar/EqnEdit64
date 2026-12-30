#include "tex_document.h"
#include "tex_scan.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace eqnedit {
namespace {

bool ascii_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

std::string trim(std::string text) {
    if (text.size() >= 3 && text.compare(0, 3, "\xEF\xBB\xBF") == 0)
        text.erase(0, 3);
    while (!text.empty() && ascii_space(static_cast<unsigned char>(text.front())))
        text.erase(text.begin());
    while (!text.empty() && ascii_space(static_cast<unsigned char>(text.back())))
        text.pop_back();
    return text;
}

bool unwrap(std::string& text, const char* open, const char* close) {
    const std::string a(open), b(close);
    if (text.size() < a.size() + b.size() || text.compare(0, a.size(), a) != 0 ||
        text.compare(text.size() - b.size(), b.size(), b) != 0)
        return false;
    text = trim(text.substr(a.size(), text.size() - a.size() - b.size()));
    return true;
}

std::string unwrap_display_math(std::string text) {
    text = trim(std::move(text));
    /* `$x$ % note`: the comment must not keep the dollars in the equation. */
    const std::string content = trim_tex(text);
    if (content != text && !content.empty() &&
        (content.front() == '$' || content.compare(0, 2, "\\[") == 0 ||
         content.compare(0, 2, "\\(") == 0))
        text = content;
    bool changed = true;
    while (changed) {
        changed = unwrap(text, "$$", "$$") ||
                  unwrap(text, "\\[", "\\]") ||
                  unwrap(text, "\\(", "\\)") ||
                  unwrap(text, "$", "$");
    }
    return text;
}

/* Like find(), but a token inside a comment or after an escaping backslash
 * is not one. */
size_t find_tex(const std::string& s, const std::string& token, size_t from = 0) {
    for (size_t i = from; i < s.size(); i = tex_next(s, i))
        if (s[i] == '\\' && s.compare(i, token.size(), token) == 0) return i;
    return std::string::npos;
}

/* Not isalpha(): in some locales that takes the bytes of an accented letter. */
bool ascii_letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

/* The code point at `at` of UTF-8 text; `at` moves past it. */
uint32_t read_utf8(const std::string& s, size_t& at) {
    const unsigned char lead = static_cast<unsigned char>(s[at++]);
    if (lead < 0x80) return lead;
    uint32_t cp = lead >= 0xF0 ? lead & 0x07u : lead >= 0xE0 ? lead & 0x0Fu
                                                             : lead & 0x1Fu;
    while (at < s.size() && (static_cast<unsigned char>(s[at]) & 0xC0) == 0x80)
        cp = (cp << 6) | (static_cast<unsigned char>(s[at++]) & 0x3Fu);
    return cp;
}

/* Words around an equation, as in a passage copied out of a paper: a letter
 * of running text, such as Japanese or an accented one, or three letters in
 * a row that stand between spaces or punctuation.  Greek letters, signs and
 * full-width letters and digits are mathematics, and so are letters beside an
 * operator. */
bool has_prose(const std::string& s) {
    const auto separates = [&s](size_t at) {
        return at >= s.size() || std::strchr(" \t\r\n.,;:!?()\"'\\%", s[at]);
    };
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == '\\') {
            size_t end = i + 1;
            while (end < s.size() && ascii_letter(s[end]))
                ++end;
            const std::string name = s.substr(i, end - i);
            if ((name == "\\begin" || name == "\\end") && end < s.size() &&
                s[end] == '{')
                end = std::min(s.find('}', end), s.size());
            i = std::max(end, tex_next(s, i));
        } else if (c >= 0x80) {
            const uint32_t cp = read_utf8(s, i);
            if ((cp >= 0xC0 && cp < 0x250 && cp != 0xD7 && cp != 0xF7) ||
                (cp >= 0x3040 && cp < 0xFE00) || (cp >= 0xFF66 && cp < 0xFFE0) ||
                (cp >= 0x20000 && cp < 0x40000))
                return true;
        } else if (ascii_letter(s[i])) {
            const size_t first = i;
            while (i < s.size() && ascii_letter(s[i])) ++i;
            if (i - first >= 3 && (first == 0 || separates(first - 1)) && separates(i))
                return true;
        } else {
            i = tex_next(s, i);
        }
    }
    return false;
}

}  // namespace

TexDocument parse_tex_document(const std::string& input) {
    TexDocument doc;
    const std::string plainBegin = "\\begin{equation}";
    const std::string plainEnd = "\\end{equation}";
    const std::string starBegin = "\\begin{equation*}";
    const std::string starEnd = "\\end{equation*}";

    size_t plain = find_tex(input, plainBegin);
    size_t star = find_tex(input, starBegin);
    size_t at = std::string::npos;
    if (plain != std::string::npos && star != std::string::npos)
        at = std::min(plain, star);
    else
        at = plain != std::string::npos ? plain : star;

    if (at == std::string::npos) {
        doc.body = unwrap_display_math(input);
        return doc;
    }

    const bool starred = at == star;
    const std::string& begin = starred ? starBegin : plainBegin;
    const std::string& end = starred ? starEnd : plainEnd;
    const size_t close = find_tex(input, end, at + begin.size());
    if (close == std::string::npos) {
        doc.body = unwrap_display_math(input);
        return doc;
    }

    doc.prefix = input.substr(0, at);
    doc.suffix = input.substr(close + end.size());
    doc.body = unwrap_display_math(
        input.substr(at + begin.size(), close - at - begin.size()));
    doc.numbered = !starred;
    doc.hadEquationEnvironment = true;
    return doc;
}

std::string normalize_tex_paste(const std::string& text) {
    const TexDocument doc = parse_tex_document(text);
    if (doc.hadEquationEnvironment) {
        /* More mathematics beside the environment is part of what was
         * copied; words around it are the passage it was copied from. */
        const std::string around = trim_tex(doc.prefix) + " " + trim_tex(doc.suffix);
        if (around != " " && !has_prose(around)) return trim(text);
    }
    return doc.body;
}

std::string compose_tex_document(const std::string& body, bool numbered,
                                 const std::string& prefix,
                                 const std::string& suffix) {
    const char* env = numbered ? "equation" : "equation*";
    std::string result = prefix + "\\begin{" + env + "}\n" + trim(body) +
                         "\n\\end{" + env + "}";
    if (suffix.empty()) result.push_back('\n');
    else result += suffix;
    return result;
}

}  // namespace eqnedit
