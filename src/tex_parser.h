/* TeX math -> structural equation tree.  Every slot is filled directly. */
#ifndef TEX_PARSER_H
#define TEX_PARSER_H

#include "equation_node.h"

#include <memory>
#include <string>
#include <vector>

namespace eqnedit {

/* Parse LaTeX math into a node tree.  Surrounding $...$ / $$...$$ / \[...\]
 * delimiters are accepted and stripped. Unsupported colour names/models return
 * null and an optional diagnostic. Other unknown control words are read past;
 * `ignored` lists them, because writing the tree back loses them.  An equation
 * nested beyond the limit returns null, with the error
 * "maximum-nesting-depth": it is never cut short. */
std::unique_ptr<LineNode> parse_latex(const std::string& latex,
                                      bool* depthExceeded = nullptr,
                                      std::string* error = nullptr,
                                      bool rejectUnsupported = false,
                                      std::vector<std::string>* ignored = nullptr);

}  // namespace eqnedit

#endif /* TEX_PARSER_H */
