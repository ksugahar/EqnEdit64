/*
 * equation_node.cpp -- NodeVisitor accept() implementations and deep copies
 */
#include "equation_node.h"

#include <algorithm>
#include <iterator>

namespace eqnedit {

void LineNode::accept(NodeVisitor& v) { v.visit(*this); }
void CharNode::accept(NodeVisitor& v) { v.visit(*this); }
void EmbellNode::accept(NodeVisitor& v) { v.visit(*this); }
void SizeNode::accept(NodeVisitor& v) { v.visit(*this); }
void FontNode::accept(NodeVisitor& v) { v.visit(*this); }
void PileNode::accept(NodeVisitor& v) { v.visit(*this); }
void MatrixNode::accept(NodeVisitor& v) { v.visit(*this); }
void FenceNode::accept(NodeVisitor& v) { v.visit(*this); }
void FracNode::accept(NodeVisitor& v) { v.visit(*this); }
void SqrtNode::accept(NodeVisitor& v) { v.visit(*this); }
void ScriptNode::accept(NodeVisitor& v) { v.visit(*this); }
void IntegralNode::accept(NodeVisitor& v) { v.visit(*this); }
void BigOpNode::accept(NodeVisitor& v) { v.visit(*this); }
void DecorationNode::accept(NodeVisitor& v) { v.visit(*this); }
void BraceDecoNode::accept(NodeVisitor& v) { v.visit(*this); }
void DiracNode::accept(NodeVisitor& v) { v.visit(*this); }
void LimNode::accept(NodeVisitor& v) { v.visit(*this); }
void FunctionNode::accept(NodeVisitor& v) { v.visit(*this); }
void TextNode::accept(NodeVisitor& v) { v.visit(*this); }
void MathbfNode::accept(NodeVisitor& v) { v.visit(*this); }
void GroupNode::accept(NodeVisitor& v) { v.visit(*this); }
void PrimeNode::accept(NodeVisitor& v) { v.visit(*this); }
void DegreeNode::accept(NodeVisitor& v) { v.visit(*this); }
void OversetNode::accept(NodeVisitor& v) { v.visit(*this); }
void RMNode::accept(NodeVisitor& v) { v.visit(*this); }

NodeList clone_list(const NodeList& list) {
    NodeList out;
    out.reserve(list.size());
    for (const NodePtr& node : list)
        out.push_back(node ? clone_node(*node) : nullptr);
    return out;
}

template <typename T>
static const T& as(const Node& n) { return static_cast<const T&>(n); }

NodePtr clone_node(const Node& n) {
    switch (n.tag()) {
    case Node::kLine: {
        const auto& s = as<LineNode>(n);
        auto c = std::make_unique<LineNode>();
        c->children = clone_list(s.children);
        c->isNull = s.isNull;
        return c;
    }
    case Node::kChar: {
        const auto& s = as<CharNode>(n);
        auto c = std::make_unique<CharNode>();
        c->typeface = s.typeface;
        c->automaticFunction = s.automaticFunction;
        c->charCode = s.charCode;
        c->ch = s.ch;
        c->latex = s.latex;
        c->delimiterScale = s.delimiterScale;
        c->delimiterCommand = s.delimiterCommand;
        c->embells = s.embells;
        return c;
    }
    case Node::kEmbell: {
        const auto& s = as<EmbellNode>(n);
        auto c = std::make_unique<EmbellNode>();
        c->embellType = s.embellType;
        c->apostrophe = s.apostrophe;
        c->content = clone_list(s.content);
        return c;
    }
    case Node::kSize: {
        auto c = std::make_unique<SizeNode>();
        c->sizeType = as<SizeNode>(n).sizeType;
        return c;
    }
    case Node::kFont: {
        const auto& s = as<FontNode>(n);
        auto c = std::make_unique<FontNode>();
        c->fontIndex = s.fontIndex;
        c->style = s.style;
        std::copy(std::begin(s.name), std::end(s.name), std::begin(c->name));
        return c;
    }
    case Node::kPile: {
        const auto& s = as<PileNode>(n);
        auto c = std::make_unique<PileNode>();
        c->halign = s.halign;
        c->kind = s.kind;
        c->ncols = s.ncols;
        c->lines = clone_list(s.lines);
        return c;
    }
    case Node::kMatrix: {
        const auto& s = as<MatrixNode>(n);
        auto c = std::make_unique<MatrixNode>();
        c->rows = s.rows;
        c->cols = s.cols;
        c->elements = clone_list(s.elements);
        c->layoutKind = s.layoutKind;
        return c;
    }
    case Node::kFence: {
        const auto& s = as<FenceNode>(n);
        auto c = std::make_unique<FenceNode>();
        c->selector = s.selector;
        c->variation = s.variation;
        c->rightSelector = s.rightSelector;
        c->content = clone_list(s.content);
        return c;
    }
    case Node::kFrac: {
        const auto& s = as<FracNode>(n);
        auto c = std::make_unique<FracNode>();
        c->slashed = s.slashed;
        c->display = s.display;
        c->numer = clone_list(s.numer);
        c->denom = clone_list(s.denom);
        return c;
    }
    case Node::kSqrt: {
        const auto& s = as<SqrtNode>(n);
        auto c = std::make_unique<SqrtNode>();
        c->content = clone_list(s.content);
        c->index = clone_list(s.index);
        c->hasIndex = s.hasIndex;
        return c;
    }
    case Node::kScript: {
        const auto& s = as<ScriptNode>(n);
        auto c = std::make_unique<ScriptNode>();
        c->base = clone_list(s.base);
        c->sub = clone_list(s.sub);
        c->sup = clone_list(s.sup);
        c->hasSub = s.hasSub;
        c->hasSup = s.hasSup;
        c->apostrophes = s.apostrophes;
        return c;
    }
    case Node::kIntegral: {
        const auto& s = as<IntegralNode>(n);
        auto c = std::make_unique<IntegralNode>();
        c->selector = s.selector;
        c->variation = s.variation;
        c->body = clone_list(s.body);
        c->lower = clone_list(s.lower);
        c->upper = clone_list(s.upper);
        c->hasLower = s.hasLower;
        c->hasUpper = s.hasUpper;
        c->hasLimits = s.hasLimits;
        return c;
    }
    case Node::kBigOp: {
        const auto& s = as<BigOpNode>(n);
        auto c = std::make_unique<BigOpNode>();
        c->selector = s.selector;
        c->body = clone_list(s.body);
        c->lower = clone_list(s.lower);
        c->upper = clone_list(s.upper);
        c->hasLower = s.hasLower;
        c->hasUpper = s.hasUpper;
        c->hasLimits = s.hasLimits;
        return c;
    }
    case Node::kDecoration: {
        const auto& s = as<DecorationNode>(n);
        auto c = std::make_unique<DecorationNode>();
        c->selector = s.selector;
        c->variation = s.variation;
        c->content = clone_list(s.content);
        return c;
    }
    case Node::kBraceDeco: {
        const auto& s = as<BraceDecoNode>(n);
        auto c = std::make_unique<BraceDecoNode>();
        c->selector = s.selector;
        c->content = clone_list(s.content);
        c->label = clone_list(s.label);
        return c;
    }
    case Node::kDirac: {
        const auto& s = as<DiracNode>(n);
        auto c = std::make_unique<DiracNode>();
        c->variation = s.variation;
        c->bra = clone_list(s.bra);
        c->ket = clone_list(s.ket);
        return c;
    }
    case Node::kLim: {
        auto c = std::make_unique<LimNode>();
        c->content = clone_list(as<LimNode>(n).content);
        return c;
    }
    case Node::kFunction: {
        const auto& s = as<FunctionNode>(n);
        auto c = std::make_unique<FunctionNode>();
        std::copy(std::begin(s.name), std::end(s.name), std::begin(c->name));
        c->isOperator = s.isOperator;
        return c;
    }
    case Node::kText: {
        const auto& s = as<TextNode>(n);
        auto c = std::make_unique<TextNode>();
        std::copy(std::begin(s.text), std::end(s.text), std::begin(c->text));
        return c;
    }
    case Node::kMathbf: {
        auto c = std::make_unique<MathbfNode>();
        c->content = clone_list(as<MathbfNode>(n).content);
        return c;
    }
    case Node::kGroup: {
        const auto& s = as<GroupNode>(n);
        auto c = std::make_unique<GroupNode>();
        c->children = clone_list(s.children);
        c->colorName = s.colorName;
        c->colorHex = s.colorHex;
        return c;
    }
    case Node::kPrime: {
        auto c = std::make_unique<PrimeNode>();
        c->count = as<PrimeNode>(n).count;
        return c;
    }
    case Node::kDegree:
        return std::make_unique<DegreeNode>();
    case Node::kOverset: {
        const auto& s = as<OversetNode>(n);
        auto c = std::make_unique<OversetNode>();
        c->over = clone_list(s.over);
        c->base = clone_list(s.base);
        c->under = s.under;
        return c;
    }
    case Node::kRM: {
        auto c = std::make_unique<RMNode>();
        c->ch = as<RMNode>(n).ch;
        return c;
    }
    }
    return nullptr;
}

static const struct { const char* command; uint32_t code; } kOperatorSigns[] = {
    {"\\int", 0x222B}, {"\\iint", 0x222C}, {"\\iiint", 0x222D},
    {"\\oint", 0x222E}, {"\\sum", 0x2211}, {"\\prod", 0x220F},
    {"\\coprod", 0x2210}, {"\\bigcup", 0x22C3}, {"\\bigcap", 0x22C2},
    {"\\oiint", 0x222F}, {"\\oiiint", 0x2230},
};

uint32_t operator_code(const std::string& command) {
    for (const auto& sign : kOperatorSigns)
        if (command == sign.command) return sign.code;
    return 0;
}

/* \oiint needs the esint package and \oiiint one that replaces the math
 * font, so a sign the editor writes itself is drawn from standard TeX. */
std::string drawn_operator_sign(uint32_t code) {
    if (code == 0x222F) return "\\mathord{\\bigcirc\\mkern-23mu\\iint}";
    if (code == 0x2230) return "\\mathord{\\bigcirc\\mkern-27mu\\iiint}";
    const char* command = operator_command(code);
    return command ? "\\mathord{" + std::string(command) + "}" : "";
}

bool is_operator_sign(const Node& node) {
    return node.tag() == Node::kChar &&
           static_cast<const CharNode&>(node).latex.rfind("\\mathord{", 0) == 0;
}

const char* operator_command(uint32_t code) {
    for (const auto& sign : kOperatorSigns)
        if (code == sign.code) return sign.command;
    return nullptr;
}

} /* namespace eqnedit */
