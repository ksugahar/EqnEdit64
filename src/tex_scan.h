/* Small readers of TeX source shared by the parser, the document splitter and
 * the editing model.  They only look at characters; no tree is involved. */
#ifndef TEX_SCAN_H
#define TEX_SCAN_H

#include <cstdint>
#include <string>

namespace eqnedit {

/* Characters XML 1.0 forbids.  They have no glyph and no meaning in an
 * equation, but one of them makes a whole SVG or Office clipboard invalid. */
inline bool is_forbidden_control(uint32_t cp) {
    return (cp < 0x20 && cp != '\t' && cp != '\n' && cp != '\r') ||
           cp == 0x7F || cp == 0xFFFE || cp == 0xFFFF;
}

/* The first position after a comment that starts at the unescaped '%' at `at`:
 * its line ending, or the end of the text. */
inline size_t tex_comment_end(const std::string& s, size_t at) {
    while (at < s.size() && s[at] != '\n' && s[at] != '\r') ++at;
    return at;
}

/* The next position of a scan that has dealt with s[at]: an escaped character
 * (\%, \{, \\) is stepped over as one, so it is never taken for syntax. */
inline size_t tex_next(const std::string& s, size_t at) {
    if (s[at] == '%') return tex_comment_end(s, at);
    const bool escape = s[at] == '\\' && at + 1 < s.size() &&
        !((s[at + 1] >= 'a' && s[at + 1] <= 'z') ||
          (s[at + 1] >= 'A' && s[at + 1] <= 'Z'));
    return at + (escape ? 2 : 1);
}

/* Text without the white space and comments before and after its content.  A
 * comment between two parts of the content stays. */
inline std::string trim_tex(const std::string& s) {
    size_t first = std::string::npos, last = 0;
    for (size_t i = 0; i < s.size();) {
        const size_t next = tex_next(s, i);
        const char c = s[i];
        if (c != '%' && c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            if (first == std::string::npos) first = i;
            last = next;
        }
        i = next;
    }
    return first == std::string::npos ? std::string()
                                      : s.substr(first, last - first);
}

}  // namespace eqnedit

#endif
