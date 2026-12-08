#pragma once

#include "math/EditorNode.h"

#include <memory>
#include <string>
#include <vector>

// Turns M++/LaTeX source into a tree of EditorNodes.
//
// Supported constructs:
//   \frac{a}{b}, \binom{n}{k}           -> FracNode (children are LineNodes)
//   \sqrt{x}, \sqrt[n]{x}              -> SqrtNode (children are LineNodes; root may be null)
//   \abs{x}, \floor{x}, \ceil{x},
//   \norm{x}                           -> DelimNode (|x|, ⌊x⌋, ⌈x⌉, ‖x‖)
//   _{i}                               -> SubNode (a subscript)
//   ^{n}                               -> ExpoNode (an exponent; the old form
//                                         \exp{base}{n} reads as base^{n})
//   \sum_{k=1}^{n}, \prod, \bigcup, \bigcap
//                                      -> BigOpNode
//   \alpha ... \omega                  -> GreekNode
//   \in, \leftarrow, \mathbb{R}, ...   -> SymbolNode (see its table)
//   \begin{matrix} a & b \\ c & d \end{matrix}
//                                      -> MatrixNode (cells are LineNodes); also
//                                         pmatrix, bmatrix, Bmatrix, vmatrix, Vmatrix, cases
//   {...}                              -> LineNode with IsBraced() == true
//   \{ \} \_ \^                        -> the text "{" / "}" / "_" / "^" (typed as text)
//   anything else                      -> TextNode (adjacent text is merged)
//
// Parsing never fails: malformed input (e.g. "\frac{a}" or an unclosed "{") is
// kept as plain text, so no characters are lost. For input without whitespace
// between a command and its arguments, concatenating ToText() of the result
// reproduces the input exactly.
class Parser {
public:
    std::vector<std::unique_ptr<EditorNode>> ParseText(const std::string& inputText);

    // Rewrites LaTeX copied from a document into the M++ dialect, for pasting:
    //   - drops $...$ / \[...\] / \(...\) delimiters and display-math environments
    //     (equation, align, ...), turning their "\\" into line breaks and
    //     dropping alignment "&"
    //   - drops sizing and style commands (\left, \right, \big..., \displaystyle,
    //     \limits, \nonumber, \label{...}) and spacing (\, \; \quad -> a space)
    //   - braces single-token arguments: x^2 -> x^{2}, \frac12 -> \frac{1}{2}
    //   - \lvert x\rvert, \left| x \right|, \lfloor, \lceil, \lVert -> \abs{...} etc.
    //   - unwraps \mathrm{..}, \text{..}, \operatorname{..}, and renames synonyms
    //     (\dfrac -> \frac, \le -> \leq, \varepsilon -> \epsilon, ...)
    // M++ source passes through unchanged (apart from a bare "x^2" becoming x^{2}).
    static std::string ImportLatex(const std::string& text);

    // Split source into tokens:
    //   - commands: a backslash plus its name ("\frac", "\alpha"), or a backslash
    //     plus one non-letter character ("\\", "\{")
    //   - single-character delimiters: { } [ ] & _ ^
    //   - runs of whitespace
    //   - runs of any other text
    // Concatenating the tokens reproduces the input exactly.
    std::vector<std::string> Tokenizer(const std::string& inputText);
};
