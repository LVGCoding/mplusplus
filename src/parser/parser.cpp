#include "parser.h"

#include "math/BigOpNode.h"
#include "math/DelimNode.h"
#include "math/ExpoNode.h"
#include "math/FracNode.h"
#include "math/GraphNode.h"
#include "math/GreekNode.h"
#include "math/LineNode.h"
#include "math/MatrixNode.h"
#include "math/Options.h"
#include "math/SqrtNode.h"
#include "math/SubNode.h"
#include "math/SymbolNode.h"
#include "math/TableNode.h"
#include "math/TextNode.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <iterator>
#include <optional>
#include <string_view>
#include <utility>

namespace {
bool IsDelimiter(char character) {
    return character == '{' || character == '}' || character == '[' || character == ']' ||
           character == '&' || character == '_' || character == '^';
}

bool IsSpace(char character) {
    return std::isspace(static_cast<unsigned char>(character)) != 0;
}

bool IsLetter(char character) {
    return std::isalpha(static_cast<unsigned char>(character)) != 0;
}

using NodeList = std::vector<std::unique_ptr<EditorNode>>;

// Where a sequence of nodes is being parsed; decides which token ends it.
enum class Context {
    TOP_LEVEL,     // ends only at end of input
    GROUP,         // ends at "}"
    OPTIONAL_ARG,  // ends at "]"
    MATRIX_CELL,   // ends at "&", "\\" or "\end"
};

// Recursive-descent parser over the token list. Command parsers restore position_
// on failure so ParseSequence() can preserve the malformed command as plain text.
class TokenParser {
public:
    explicit TokenParser(const std::vector<std::string>& tokens) : tokens_(tokens) {}

    NodeList ParseAll() {
        return ParseSequence(Context::TOP_LEVEL);
    }

private:
    const std::vector<std::string>& tokens_;
    std::size_t position_ = 0;

    bool AtEnd() const {
        return position_ >= tokens_.size();
    }

    const std::string& Peek() const {
        static const std::string EMPTY_TOKEN;
        return AtEnd() ? EMPTY_TOKEN : tokens_[position_];
    }

    bool PeekIs(const char* token) const {
        return !AtEnd() && tokens_[position_] == token;
    }

    void SkipWhitespace() {
        while (!AtEnd() && !tokens_[position_].empty() && IsSpace(tokens_[position_][0])) {
            ++position_;
        }
    }

    bool EndsSequence(Context context) const {
        if (AtEnd()) {
            return true;
        }
        const std::string& token = tokens_[position_];
        switch (context) {
        case Context::TOP_LEVEL:
            return false;
        case Context::GROUP:
            return token == "}";
        case Context::OPTIONAL_ARG:
            return token == "]";
        case Context::MATRIX_CELL:
            return token == "&" || token == "\\\\" || token == "\\end";
        }
        return false;
    }

    NodeList ParseSequence(Context context) {
        NodeList nodes;
        std::string pendingText;

        auto flushText = [&]() {
            if (!pendingText.empty()) {
                nodes.push_back(std::make_unique<TextNode>(std::move(pendingText)));
                pendingText.clear();
            }
        };
        auto push = [&](std::unique_ptr<EditorNode> node) {
            flushText();
            nodes.push_back(std::move(node));
        };

        while (!EndsSequence(context)) {
            const std::string& token = Peek();
            std::unique_ptr<EditorNode> node;

            if (token == "_") {
                // _{index}: a subscript. A lone _ stays text.
                ++position_;
                if (auto index = ParseBracedGroup()) {
                    push(std::make_unique<SubNode>(std::make_unique<LineNode>(std::move(*index))));
                    continue;
                }
                --position_;
            } else if (token == "^") {
                // ^{exponent}. A lone ^ stays text.
                ++position_;
                if (auto exponent = ParseBracedGroup()) {
                    push(std::make_unique<ExpoNode>(
                        std::make_unique<LineNode>(std::move(*exponent))));
                    continue;
                }
                --position_;
            } else if (token == "{") {
                if (auto group = ParseBracedGroup()) {
                    push(std::make_unique<LineNode>(std::move(*group), true));
                    continue;
                }
            } else if (token == "\\exp") {
                // The old form \exp{base}{exponent}: the base, then ^{exponent}.
                if (auto parts = ParseOldExpo()) {
                    if (!parts->base.empty()) {
                        const bool wrap = !SingleTerm(parts->base);
                        if (wrap) {
                            pendingText += '(';
                        }
                        for (auto& part : parts->base) {
                            if (auto* text = dynamic_cast<TextNode*>(part.get())) {
                                pendingText += text->GetText();
                            } else {
                                push(std::move(part));
                            }
                        }
                        if (wrap) {
                            pendingText += ')';
                        }
                    }
                    push(std::make_unique<ExpoNode>(
                        std::make_unique<LineNode>(std::move(parts->exponent))));
                    continue;
                }
            } else if (token == "\\frac" || token == "\\binom") {
                node = ParseFrac();
            } else if (token == "\\sqrt") {
                node = ParseSqrt();
            } else if (token == "\\begin") {
                node = ParseGraph();
                if (!node) {
                    node = ParseTable();
                }
                if (!node) {
                    node = ParseMatrix();
                }
            } else if (token.size() > 1 && token[0] == '\\' &&
                       DelimNode::KindFromCommand(std::string_view(token).substr(1))) {
                node = ParseDelimited();
            } else if (token.size() > 1 && token[0] == '\\' &&
                       BigOpNode::KindFromCommand(std::string_view(token).substr(1))) {
                node = ParseBigOp();
            } else if (token == "\\mathbb" || token == "\\hat") {
                node = ParseBlackboard();
            } else if (token.size() > 1 && token[0] == '\\') {
                const std::string_view name = std::string_view(token).substr(1);
                if (auto symbol = GreekNode::SymbolFromName(name)) {
                    node = std::make_unique<GreekNode>(*symbol);
                    ++position_;
                } else if (auto index = SymbolNode::IndexOf(name)) {
                    node = std::make_unique<SymbolNode>(*index);
                    ++position_;
                }
                // A space between a command word and a letter (\alpha b) only
                // separates them, so it isn't text. LineNode::ToText writes it
                // back in exactly these cases: before a letter or another space.
                if (node && IsLetter(token.back()) && SeparatingSpaceFollows()) {
                    push(std::move(node));
                    pendingText += Peek().substr(1);
                    ++position_;
                    continue;
                }
            }

            if (node) {
                push(std::move(node));
            } else if (token == "\\{" || token == "\\}" || token == "\\_" || token == "\\^") {
                // A brace, underscore or caret typed as text (see TextNode::ToText).
                pendingText += token[1];
                ++position_;
            } else {
                // Plain text, an unknown command, or a construct that failed to parse.
                pendingText += token;
                ++position_;
            }
        }

        flushText();
        return nodes;
    }

    // Parses "{...}" and returns its contents, or nullptr (with position_ unchanged)
    // if the brace is never closed.
    std::unique_ptr<NodeList> ParseBracedGroup() {
        const std::size_t start = position_;
        if (!PeekIs("{")) {
            return nullptr;
        }
        ++position_;
        auto contents = std::make_unique<NodeList>(ParseSequence(Context::GROUP));
        if (!PeekIs("}")) {
            position_ = start;
            return nullptr;
        }
        ++position_;
        return contents;
    }

    // A required command argument "{...}" as an unbraced LineNode. The enclosing
    // command parser restores skipped whitespace if any required argument is missing.
    std::unique_ptr<EditorNode> ParseArgument() {
        SkipWhitespace();
        auto contents = ParseBracedGroup();
        if (!contents) {
            return nullptr;
        }
        return std::make_unique<LineNode>(std::move(*contents));
    }

    // True if the next token is whitespace starting with a space that is
    // followed by a letter or another space.
    bool SeparatingSpaceFollows() const {
        if (AtEnd() || Peek()[0] != ' ') {
            return false;
        }
        const std::string& space = Peek();
        if (space.size() > 1) {
            return space[1] == ' ';
        }
        return position_ + 1 < tokens_.size() && IsLetter(tokens_[position_ + 1][0]);
    }

    // \mathbb{R} and the other built-in sets, and \hat{i}: symbols in
    // SymbolNode's table written as a command with one braced letter.
    std::unique_ptr<EditorNode> ParseBlackboard() {
        if (position_ + 3 < tokens_.size() && tokens_[position_ + 1] == "{" &&
            tokens_[position_ + 3] == "}") {
            const std::string name =
                tokens_[position_].substr(1) + "{" + tokens_[position_ + 2] + "}";
            if (auto index = SymbolNode::IndexOf(name)) {
                position_ += 4;
                return std::make_unique<SymbolNode>(*index);
            }
        }
        return nullptr;
    }

    std::unique_ptr<EditorNode> ParseFrac() {
        const std::size_t start = position_;
        ++position_;  // \frac
        auto numerator = ParseArgument();
        auto denominator = numerator ? ParseArgument() : nullptr;
        if (!numerator || !denominator) {
            position_ = start;
            return nullptr;
        }
        return std::make_unique<FracNode>(std::move(numerator), std::move(denominator),
                                          tokens_[start] == "\\binom");
    }

    // \sum_{lower}^{upper} and the other big operators. Either limit may be
    // missing (\sum_{x \in S}), they may come in either order, and spaces may
    // come before them (\sum _{k}); a missing limit is left empty.
    std::unique_ptr<EditorNode> ParseBigOp() {
        const auto kind = BigOpNode::KindFromCommand(std::string_view(Peek()).substr(1));
        ++position_;
        std::unique_ptr<NodeList> lower;
        std::unique_ptr<NodeList> upper;
        while (true) {
            const std::size_t before = position_;
            SkipWhitespace();
            std::unique_ptr<NodeList>* limit = nullptr;
            if (!lower && PeekIs("_")) {
                limit = &lower;
            } else if (!upper && PeekIs("^")) {
                limit = &upper;
            }
            if (limit) {
                ++position_;
                if ((*limit = ParseBracedGroup())) {
                    continue;
                }
            }
            position_ = before;
            break;
        }
        auto line = [](std::unique_ptr<NodeList> nodes) {
            return std::make_unique<LineNode>(nodes ? std::move(*nodes) : NodeList{});
        };
        return std::make_unique<BigOpNode>(*kind, line(std::move(lower)), line(std::move(upper)));
    }

    // \abs{x}, \floor{x}, \ceil{x}
    std::unique_ptr<EditorNode> ParseDelimited() {
        const std::size_t start = position_;
        const auto kind = DelimNode::KindFromCommand(std::string_view(Peek()).substr(1));
        ++position_;
        auto argument = ParseArgument();
        if (!argument) {
            position_ = start;
            return nullptr;
        }
        return std::make_unique<DelimNode>(*kind, std::move(argument));
    }

    struct OldExpo {
        NodeList base;
        NodeList exponent;
    };

    // \exp{base}{exponent}, how exponents were saved before ^{…}.
    std::optional<OldExpo> ParseOldExpo() {
        const std::size_t start = position_;
        ++position_;  // \exp
        SkipWhitespace();
        auto base = ParseBracedGroup();
        std::unique_ptr<NodeList> exponent;
        if (base) {
            SkipWhitespace();
            exponent = ParseBracedGroup();
        }
        if (!base || !exponent) {
            position_ = start;
            return std::nullopt;
        }
        return OldExpo{std::move(*base), std::move(*exponent)};
    }

    // Whether an old \exp base can go before ^ as it is: a name or number, or
    // one structure. Anything else (a+b) gets parentheses.
    static bool SingleTerm(const NodeList& nodes) {
        if (nodes.size() != 1) {
            return false;
        }
        const auto* text = dynamic_cast<const TextNode*>(nodes[0].get());
        if (!text) {
            return true;
        }
        const std::string& value = text->GetText();
        return !value.empty() && std::all_of(value.begin(), value.end(), [](char c) {
            return std::isalnum(static_cast<unsigned char>(c)) || c == '.' ||
                   static_cast<unsigned char>(c) >= 0x80;
        });
    }

    std::unique_ptr<EditorNode> ParseSqrt() {
        const std::size_t start = position_;
        ++position_;  // \sqrt
        SkipWhitespace();

        std::unique_ptr<EditorNode> root;
        if (PeekIs("[")) {
            ++position_;
            auto contents = ParseSequence(Context::OPTIONAL_ARG);
            if (!PeekIs("]")) {
                position_ = start;
                return nullptr;
            }
            ++position_;
            root = std::make_unique<LineNode>(std::move(contents));
        }

        auto argument = ParseArgument();
        if (!argument) {
            position_ = start;
            return nullptr;
        }
        return std::make_unique<SqrtNode>(std::move(root), std::move(argument));
    }

    // Reads "{name}" where name is a single text token, e.g. the "{pmatrix}"
    // after \begin. Returns an empty string (with position_ unchanged) on failure.
    std::string ParseEnvironmentName() {
        const std::size_t start = position_;
        SkipWhitespace();
        if (position_ + 2 < tokens_.size() && tokens_[position_] == "{" &&
            tokens_[position_ + 2] == "}") {
            std::string name = tokens_[position_ + 1];
            position_ += 3;
            return name;
        }
        position_ = start;
        return {};
    }

    // Math stored as an option value (a title or axis label), as an editable line.
    static std::unique_ptr<EditorNode> LineFrom(const std::string& text) {
        return std::make_unique<LineNode>(Parser().ParseText(text));
    }

    // An object's optional "[options]", read as raw text (braces included) for
    // its settings to interpret (see Options.h). Absent options read as "".
    // Returns false for an unclosed "[" or unbalanced braces; the caller then
    // restores position_.
    bool ParseRawOptions(std::string& options) {
        options.clear();
        if (!PeekIs("[")) {
            return true;
        }
        ++position_;
        int depth = 0;
        while (!AtEnd()) {
            const std::string& token = tokens_[position_++];
            if (token == "]" && depth == 0) {
                return true;
            }
            if (token == "{") {
                ++depth;
            } else if (token == "}" && --depth < 0) {
                return false;
            }
            options += token;
        }
        return false;  // unclosed "["
    }

    // \begin{graph}[options] f1 \\ f2 \end{graph}
    std::unique_ptr<EditorNode> ParseGraph() {
        const std::size_t start = position_;
        ++position_;  // \begin
        std::string options;
        if (ParseEnvironmentName() != GraphNode::ENVIRONMENT || !ParseRawOptions(options)) {
            position_ = start;
            return nullptr;
        }

        std::vector<std::unique_ptr<EditorNode>> functions;
        while (true) {
            functions.push_back(std::make_unique<LineNode>(ParseSequence(Context::MATRIX_CELL)));
            if (AtEnd()) {
                break;  // missing \end
            }
            const std::string token = Peek();
            ++position_;
            if (token == "\\\\") {
                continue;
            }
            if (token == "\\end" && ParseEnvironmentName() == GraphNode::ENVIRONMENT) {
                // The title and axis labels are editable math; the rest are settings.
                std::unique_ptr<EditorNode> title;
                std::unique_ptr<EditorNode> xLabel = LineFrom("x");
                std::unique_ptr<EditorNode> yLabel = LineFrom("y");
                std::vector<options::Option> rest;
                for (auto& [key, value] : options::Parse(options)) {
                    if (key == "title") {
                        title = LineFrom(value);
                    } else if (key == "xlabel") {
                        xLabel = LineFrom(value);
                    } else if (key == "ylabel") {
                        yLabel = LineFrom(value);
                    } else {
                        rest.emplace_back(std::move(key), std::move(value));
                    }
                }
                return std::make_unique<GraphNode>(GraphSettings::FromOptions(rest),
                                                   std::move(title),
                                                   std::move(xLabel),
                                                   std::move(yLabel),
                                                   std::move(functions));
            }
            break;  // "&", or \end of a different environment
        }

        position_ = start;
        return nullptr;
    }

    // \begin{table}[options] a & b \\ c & d \end{table}
    std::unique_ptr<EditorNode> ParseTable() {
        const std::size_t start = position_;
        ++position_;  // \begin
        std::string options;
        if (ParseEnvironmentName() != TableNode::ENVIRONMENT || !ParseRawOptions(options)) {
            position_ = start;
            return nullptr;
        }

        std::vector<MatrixNode::Row> rows(1);
        while (true) {
            rows.back().push_back(std::make_unique<LineNode>(ParseSequence(Context::MATRIX_CELL)));
            if (AtEnd()) {
                break;  // missing \end
            }
            const std::string token = Peek();
            ++position_;
            if (token == "&") {
                continue;
            }
            if (token == "\\\\") {
                rows.emplace_back();
                continue;
            }
            if (token == "\\end" && ParseEnvironmentName() == TableNode::ENVIRONMENT) {
                std::unique_ptr<EditorNode> title;
                bool header = false;
                std::vector<options::Option> unknown;
                for (auto& [key, value] : options::Parse(options)) {
                    if (key == "title") {
                        title = LineFrom(value);
                    } else if (key == "header") {
                        options::ParseBool(value, header);
                    } else {
                        unknown.emplace_back(std::move(key), std::move(value));
                    }
                }
                return std::make_unique<TableNode>(
                    std::move(title), header, std::move(unknown), std::move(rows));
            }
            break;  // \end of a different environment
        }

        position_ = start;
        return nullptr;
    }

    std::unique_ptr<EditorNode> ParseMatrix() {
        const std::size_t start = position_;
        ++position_;  // \begin
        const std::string environment = ParseEnvironmentName();
        if (!MatrixNode::IsMatrixEnvironment(environment)) {
            position_ = start;
            return nullptr;
        }

        std::vector<MatrixNode::Row> rows(1);
        while (true) {
            rows.back().push_back(std::make_unique<LineNode>(ParseSequence(Context::MATRIX_CELL)));
            if (AtEnd()) {
                break;  // missing \end
            }
            const std::string token = Peek();
            ++position_;
            if (token == "&") {
                continue;
            }
            if (token == "\\\\") {
                rows.emplace_back();
                continue;
            }
            // token == "\end"
            if (ParseEnvironmentName() == environment) {
                return std::make_unique<MatrixNode>(environment, std::move(rows));
            }
            break;  // \end of a different environment
        }

        position_ = start;
        return nullptr;
    }
};
}  // namespace

std::vector<std::unique_ptr<EditorNode>> Parser::ParseText(const std::string& inputText) {
    const std::vector<std::string> tokens = Tokenizer(inputText);
    return TokenParser(tokens).ParseAll();
}

std::vector<std::string> Parser::Tokenizer(const std::string& inputText) {
    std::vector<std::string> tokens;
    std::string currentToken;

    auto flushToken = [&]() {
        if (!currentToken.empty()) {
            tokens.push_back(std::move(currentToken));
            currentToken.clear();
        }
    };

    std::size_t index = 0;
    while (index < inputText.size()) {
        const char character = inputText[index];

        if (character == '\\') {
            // Command: "\name" or a single escaped character like "\\" or "\{".
            flushToken();
            std::size_t end = index + 1;
            if (end < inputText.size() && IsLetter(inputText[end])) {
                while (end < inputText.size() && IsLetter(inputText[end])) {
                    ++end;
                }
            } else if (end < inputText.size()) {
                ++end;
            }
            tokens.push_back(inputText.substr(index, end - index));
            index = end;
        } else if (IsDelimiter(character)) {
            flushToken();
            tokens.emplace_back(1, character);
            ++index;
        } else if (IsSpace(character)) {
            flushToken();
            std::size_t end = index;
            while (end < inputText.size() && IsSpace(inputText[end])) {
                ++end;
            }
            tokens.push_back(inputText.substr(index, end - index));
            index = end;
        } else {
            currentToken += character;
            ++index;
        }
    }
    flushToken();

    return tokens;
}

namespace {
// --- Pasting LaTeX from a document (Parser::ImportLatex) ---

bool IsWhitespaceToken(const std::string& token) {
    return !token.empty() && IsSpace(token[0]);
}

bool IsCommandToken(const std::string& token) {
    return token.size() > 1 && token[0] == '\\';
}

// The byte length of the UTF-8 character text starts with.
std::size_t FirstCharLength(const std::string& text) {
    const auto lead = static_cast<unsigned char>(text[0]);
    const std::size_t length = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
    return std::min(length, text.size());
}

template <std::size_t N>
bool OneOf(const std::string_view (&list)[N], std::string_view value) {
    return std::find(std::begin(list), std::end(list), value) != std::end(list);
}

// Environments that only mark display math; their contents are kept.
constexpr std::string_view MATH_ENVIRONMENTS[] = {
    "equation", "equation*", "align",     "align*",    "aligned",   "alignat",
    "alignat*", "gather",    "gather*",   "gathered",  "multline",  "multline*",
    "split",    "eqnarray",  "eqnarray*", "flalign",   "flalign*",  "displaymath",
    "math",     "dmath",     "dmath*",
};

// \left, \right and the manual sizes; each takes a delimiter after it.
constexpr std::string_view SIZING[] = {
    "\\left",  "\\right", "\\middle", "\\big",   "\\Big",   "\\bigg",  "\\Bigg",
    "\\bigl",  "\\bigr",  "\\Bigl",   "\\Bigr",  "\\biggl", "\\biggr", "\\Biggl",
    "\\Biggr", "\\bigm",  "\\Bigm",   "\\biggm", "\\Biggm",
};

// Commands that only affect typesetting.
constexpr std::string_view DROPPED[] = {
    "\\displaystyle", "\\textstyle", "\\scriptstyle", "\\scriptscriptstyle",
    "\\limits",       "\\nolimits",  "\\nonumber",    "\\notag",
    "\\!",            "\\nobreak",   "\\allowbreak",  "\\mathstrut",
};

constexpr std::string_view SPACES[] = {
    "\\,", "\\;", "\\:", "\\>", "\\ ", "\\quad", "\\qquad", "\\enspace", "\\thinspace",
};

// Commands whose argument is dropped with them.
constexpr std::string_view DROPPED_WITH_ARGUMENT[] = {"\\label", "\\tag", "\\hspace", "\\vspace"};

// Font and text commands: their argument is kept as plain math.
constexpr std::string_view UNWRAPPED[] = {
    "\\mathrm", "\\text",   "\\textrm",     "\\textnormal", "\\mathit", "\\mathbf",
    "\\mathsf", "\\mathtt", "\\textbf",     "\\textit",     "\\boldsymbol",
    "\\bm",     "\\mbox",   "\\operatorname", "\\mathnormal", "\\mathcal", "\\mathscr",
};

// Commands taking one required argument that M++ needs braced.
constexpr std::string_view ONE_ARGUMENT[] = {"\\abs", "\\floor", "\\ceil", "\\norm",
                                             "\\mathbb", "\\hat"};

struct Rename {
    std::string_view from;
    std::string_view to;
};

// LaTeX synonyms for what M++ writes another way.
constexpr Rename RENAMES[] = {
    {"\\dfrac", "\\frac"},     {"\\tfrac", "\\frac"},       {"\\cfrac", "\\frac"},
    {"\\dbinom", "\\binom"},   {"\\tbinom", "\\binom"},
    {"\\le", "\\leq"},         {"\\leqslant", "\\leq"},     {"\\ge", "\\geq"},
    {"\\geqslant", "\\geq"},   {"\\ne", "\\neq"},           {"\\rightarrow", "\\to"},
    {"\\gets", "\\leftarrow"}, {"\\lnot", "\\neg"},         {"\\wedge", "\\land"},
    {"\\vee", "\\lor"},        {"\\varnothing", "\\emptyset"}, {"\\varepsilon", "\\epsilon"},
    {"\\varphi", "\\phi"},     {"\\vartheta", "\\theta"},   {"\\varrho", "\\rho"},
    {"\\varsigma", "\\sigma"}, {"\\varpi", "\\pi"},         {"\\ldots", "..."},
    {"\\cdots", "..."},        {"\\dots", "..."},           {"\\dotsc", "..."},
    {"\\dotsb", "..."},        {"\\colon", ":"},            {"\\lbrace", "\\{"},
    {"\\rbrace", "\\}"},       {"\\vert", "|"},             {"\\lvert", "|"},
    {"\\rvert", "|"},          {"\\mid", "|"},              {"\\Vert", "‖"},
    {"\\lVert", "‖"},          {"\\rVert", "‖"},            {"\\|", "‖"},
    {"\\lfloor", "⌊"},         {"\\rfloor", "⌋"},           {"\\lceil", "⌈"},
    {"\\rceil", "⌉"},          {"\\langle", "⟨"},           {"\\rangle", "⟩"},
    {"\\lbrack", "["},         {"\\rbrack", "]"},
};

std::string_view Renamed(std::string_view command) {
    for (const auto& rename : RENAMES) {
        if (rename.from == command) {
            return rename.to;
        }
    }
    return command;
}

// Walks the tokens once, writing M++ source. Groups and paired delimiters are
// read recursively so their arguments can be braced.
class LatexImporter {
public:
    LatexImporter(std::vector<std::string> tokens, bool math)
        : tokens_(std::move(tokens)), wrappedInMath_(math) {
        SplitSizedDelimiters();
    }

    std::string Run() {
        return Sequence(nullptr, false);
    }

    bool SawMath() const {
        return sawMath_;
    }

private:
    std::vector<std::string> tokens_;
    std::size_t position_ = 0;
    std::vector<std::string> environments_;
    bool wrappedInMath_ = false;
    int displayDepth_ = 0;  // inside \[ \] or \( \)
    bool sawMath_ = false;

    bool AtEnd() const {
        return position_ >= tokens_.size();
    }

    bool PeekIs(std::string_view token) const {
        return !AtEnd() && tokens_[position_] == token;
    }

    void SkipWhitespace() {
        while (!AtEnd() && IsWhitespaceToken(tokens_[position_])) {
            ++position_;
        }
    }

    std::size_t NextNonSpace(std::size_t at) const {
        while (at < tokens_.size() && IsWhitespaceToken(tokens_[at])) {
            ++at;
        }
        return at;
    }

    bool InMathEnvironment() const {
        return !environments_.empty() && OneOf(MATH_ENVIRONMENTS, environments_.back());
    }

    // Inside math pasted from a document, where a line break is only a space.
    bool InDocumentMath() const {
        return wrappedInMath_ || displayDepth_ > 0 || InMathEnvironment();
    }

    // "\left(x" tokenizes as \left, "(x": split the delimiter off so it is a
    // token of its own.
    void SplitSizedDelimiters() {
        for (std::size_t i = 0; i < tokens_.size(); ++i) {
            if (!OneOf(SIZING, tokens_[i])) {
                continue;
            }
            const std::size_t at = NextNonSpace(i + 1);
            if (at >= tokens_.size() || IsCommandToken(tokens_[at])) {
                continue;
            }
            const std::size_t length = FirstCharLength(tokens_[at]);
            if (length < tokens_[at].size()) {
                std::string rest = tokens_[at].substr(length);
                tokens_[at].resize(length);
                tokens_.insert(tokens_.begin() + static_cast<std::ptrdiff_t>(at) + 1,
                               std::move(rest));
            }
        }
    }

    // A delimiter written with \left, \right or a size, at token `at`.
    struct Sized {
        char side;  // 'l' opens, 'r' closes, 'm' neither
        std::string delimiter;
        std::size_t end;
    };

    std::optional<Sized> SizedAt(std::size_t at) const {
        if (at >= tokens_.size() || !OneOf(SIZING, tokens_[at])) {
            return std::nullopt;
        }
        const std::string& command = tokens_[at];
        char side = 'm';
        if (command == "\\left" || command.back() == 'l') {
            side = 'l';
        } else if (command == "\\right" || command.back() == 'r') {
            side = 'r';
        }
        const std::size_t delimiter = NextNonSpace(at + 1);
        if (delimiter >= tokens_.size()) {
            return Sized{side, {}, delimiter};
        }
        return Sized{side, tokens_[delimiter], delimiter + 1};
    }

    // The M++ command a delimiter pair becomes: "abs", "norm", "floor", "ceil".
    static std::string_view PairKind(std::string_view delimiter) {
        if (delimiter == "|" || delimiter == "\\vert" || delimiter == "\\lvert" ||
            delimiter == "\\rvert") {
            return "abs";
        }
        if (delimiter == "\\|" || delimiter == "\\Vert" || delimiter == "\\lVert" ||
            delimiter == "\\rVert") {
            return "norm";
        }
        if (delimiter == "\\lfloor" || delimiter == "\\rfloor") {
            return "floor";
        }
        if (delimiter == "\\lceil" || delimiter == "\\rceil") {
            return "ceil";
        }
        return {};
    }

    // An opening (side 'l') or closing ('r') delimiter of a pair at `at`.
    std::string_view PairAt(std::size_t at, char side, std::size_t& end) const {
        if (at >= tokens_.size()) {
            return {};
        }
        if (auto sized = SizedAt(at)) {
            end = sized->end;
            return sized->side == side ? PairKind(sized->delimiter) : std::string_view{};
        }
        const std::string& token = tokens_[at];
        const bool opens = token == "\\lvert" || token == "\\lVert" || token == "\\lfloor" ||
                           token == "\\lceil";
        const bool closes = token == "\\rvert" || token == "\\rVert" || token == "\\rfloor" ||
                            token == "\\rceil";
        if ((side == 'l' && opens) || (side == 'r' && closes)) {
            end = at + 1;
            return PairKind(token);
        }
        return {};
    }

    // Items up to the end, a "}" (when nested) or the closing delimiter of `pair`.
    std::string Sequence(const std::string_view* pair, bool nested) {
        std::string out;
        while (!AtEnd()) {
            if (nested && PeekIs("}")) {
                break;
            }
            std::size_t end = 0;
            if (pair && PairAt(position_, 'r', end) == *pair) {
                break;
            }
            out += Item();
        }
        return out;
    }

    // One argument: a braced group's contents, a command (with its own
    // arguments), or one character of text. nullopt (nothing read) if none.
    std::optional<std::string> Argument() {
        const std::size_t start = position_;
        SkipWhitespace();
        if (AtEnd()) {
            position_ = start;
            return std::nullopt;
        }
        const std::string token = tokens_[position_];
        if (token == "{") {
            ++position_;
            std::string inner = Sequence(nullptr, true);
            if (PeekIs("}")) {
                ++position_;
                return inner;
            }
            position_ = start;
            return std::nullopt;
        }
        if (token == "}" || token == "&" || token == "_" || token == "^" || token == "[" ||
            token == "]" || token == "\\\\" || token == "\\end") {
            position_ = start;
            return std::nullopt;
        }
        if (IsCommandToken(token)) {
            return Item();
        }
        const std::size_t length = FirstCharLength(token);
        if (length == token.size()) {
            ++position_;
        } else {
            tokens_[position_] = token.substr(length);
        }
        return token.substr(0, length);
    }

    // \begin{name} or \end{name}.
    std::string Environment() {
        const std::string command = tokens_[position_++];
        const std::size_t afterCommand = position_;
        SkipWhitespace();
        if (!(position_ + 2 < tokens_.size() && PeekIs("{") &&
              tokens_[position_ + 2] == "}")) {
            position_ = afterCommand;
            return command;
        }
        const std::string name = tokens_[position_ + 1];
        position_ += 3;
        const bool math = OneOf(MATH_ENVIRONMENTS, name);
        if (command == "\\begin") {
            environments_.push_back(name);
            if (math) {
                sawMath_ = true;
                if (name.rfind("alignat", 0) == 0) {
                    Argument();  // the column count
                }
                return "";
            }
            return "\\begin{" + name + "}";
        }
        if (!environments_.empty() && environments_.back() == name) {
            environments_.pop_back();
        }
        return math ? "" : "\\end{" + name + "}";
    }

    std::string Item() {
        const std::string token = tokens_[position_];

        // \left| x \right|, \lfloor x \rfloor, ... -> \abs{x}, \floor{x}, ...
        std::size_t end = 0;
        const std::string_view pair = PairAt(position_, 'l', end);
        if (!pair.empty()) {
            const std::size_t open = position_;
            position_ = end;
            std::string inner = Sequence(&pair, true);
            std::size_t closeEnd = 0;
            if (!AtEnd() && PairAt(position_, 'r', closeEnd) == pair) {
                position_ = closeEnd;
                return "\\" + std::string(pair) + "{" + inner + "}";
            }
            // Unmatched: keep the opening delimiter as text.
            const auto sized = SizedAt(open);
            return std::string(Renamed(sized ? sized->delimiter : tokens_[open])) + inner;
        }
        if (auto sized = SizedAt(position_)) {
            position_ = sized->end;
            if (sized->delimiter.empty() || sized->delimiter == ".") {
                return "";
            }
            return std::string(Renamed(sized->delimiter));
        }

        if (token == "{") {
            ++position_;
            std::string inner = Sequence(nullptr, true);
            if (PeekIs("}")) {
                ++position_;
                return "{" + inner + "}";
            }
            return "{" + inner;
        }
        if (token == "_" || token == "^") {
            ++position_;
            if (auto argument = Argument()) {
                return token + "{" + *argument + "}";
            }
            return token;
        }
        if (token == "\\begin" || token == "\\end") {
            return Environment();
        }
        if (token == "\\[" || token == "\\(") {
            ++position_;
            ++displayDepth_;
            sawMath_ = true;
            return "";
        }
        if (token == "\\]" || token == "\\)") {
            ++position_;
            displayDepth_ = std::max(0, displayDepth_ - 1);
            return "";
        }
        if (token == "&" && InMathEnvironment()) {
            ++position_;
            return "";
        }
        if (token == "\\\\" && (environments_.empty() || InMathEnvironment())) {
            // A line break; drop a spacing argument (\\[2pt]) and the
            // source's own line break after it.
            ++position_;
            if (PeekIs("[")) {
                const std::size_t start = position_;
                while (!AtEnd() && !PeekIs("]")) {
                    ++position_;
                }
                position_ = AtEnd() ? start : position_ + 1;
            }
            SkipWhitespace();
            return "\n";
        }
        if (IsWhitespaceToken(token)) {
            ++position_;
            if (InDocumentMath() && token.find_first_of("\r\n") != std::string::npos) {
                return " ";
            }
            return token;
        }
        if (!IsCommandToken(token)) {
            ++position_;
            const std::size_t comment = InDocumentMath() ? token.find('%') : std::string::npos;
            if (comment != std::string::npos) {
                // A comment, to the end of the line.
                while (!AtEnd() && tokens_[position_].find('\n') == std::string::npos) {
                    ++position_;
                }
                return token.substr(0, comment);
            }
            return token;
        }

        const std::string command(Renamed(token));
        if (!IsCommandToken(command)) {
            ++position_;
            return command;  // renamed to text, e.g. \ldots -> ...
        }
        if (OneOf(DROPPED, command)) {
            ++position_;
            return "";
        }
        if (OneOf(SPACES, command)) {
            ++position_;
            return " ";
        }
        if (OneOf(DROPPED_WITH_ARGUMENT, command)) {
            ++position_;
            if (PeekIs("*")) {
                ++position_;  // \tag*{...}
            }
            Argument();
            return "";
        }
        if (OneOf(UNWRAPPED, command)) {
            ++position_;
            return Argument().value_or("");
        }
        if (command == "\\frac" || command == "\\binom") {
            ++position_;
            const std::size_t start = position_;
            auto numerator = Argument();
            auto denominator = numerator ? Argument() : std::nullopt;
            if (numerator && denominator) {
                return command + "{" + *numerator + "}{" + *denominator + "}";
            }
            position_ = start;
            return command;
        }
        if (command == "\\sqrt") {
            ++position_;
            const std::size_t start = position_;
            SkipWhitespace();
            std::string root;
            if (PeekIs("[")) {
                ++position_;
                while (!AtEnd() && !PeekIs("]") && !PeekIs("}")) {
                    root += Item();
                }
                if (!PeekIs("]")) {
                    position_ = start;
                    return command;
                }
                ++position_;
                root = "[" + root + "]";
            }
            if (auto argument = Argument()) {
                return "\\sqrt" + root + "{" + *argument + "}";
            }
            position_ = start;
            return command;
        }
        if (OneOf(ONE_ARGUMENT, command)) {
            ++position_;
            const std::size_t start = position_;
            if (auto argument = Argument()) {
                return command + "{" + *argument + "}";
            }
            position_ = start;
            return command;
        }
        ++position_;
        return command;
    }
};

std::string Trim(const std::string& text) {
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const std::size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}
}  // namespace

std::string Parser::ImportLatex(const std::string& text) {
    // $...$ or $$...$$ around the whole paste.
    std::string body = Trim(text);
    bool wrapped = false;
    for (const std::string_view fence : {"$$", "$"}) {
        if (body.size() >= 2 * fence.size() && body.compare(0, fence.size(), fence) == 0 &&
            body.compare(body.size() - fence.size(), fence.size(), fence) == 0) {
            body = body.substr(fence.size(), body.size() - 2 * fence.size());
            wrapped = true;
            break;
        }
    }
    if (!wrapped) {
        body = text;
    }

    LatexImporter importer(Parser().Tokenizer(body), wrapped);
    std::string result = importer.Run();
    return wrapped || importer.SawMath() ? Trim(result) : result;
}
