#pragma once

#include "layout_common.h"
#include "layout_state.h"
#include "math/BigOpNode.h"
#include "math/DelimNode.h"
#include "math/ExpoNode.h"
#include "math/FracNode.h"
#include "math/GraphNode.h"
#include "math/GreekNode.h"
#include "math/LineNode.h"
#include "math/MatrixNode.h"
#include "math/SqrtNode.h"
#include "math/SubNode.h"
#include "math/SymbolNode.h"
#include "math/TableNode.h"

#include <functional>
#include <memory>
#include <string_view>
#include <vector>

namespace layout_internal {
// One entry of the math popup. `createNode` builds the node it inserts; the popup
// also renders one copy of it as the item's preview (see MathMenuPreview), so
// the preview always matches what ends up in the document. Empty slots
// (LineNodes with nothing in them) show as grey placeholder boxes.
struct MathMenuItem {
    std::string_view label;
    std::function<std::unique_ptr<EditorNode>()> createNode;
    // Optional: a different node to show as the preview, for objects too big
    // to show as they are (e.g. a small icon for a graph).
    std::function<std::unique_ptr<EditorNode>()> createPreview = {};
};

// Insert `node` at the cursor of the active M++ file (no-op for other files).
inline void InsertIntoActiveFile(Editor& editor,
                                 std::unique_ptr<EditorNode> node) {
    auto* file = dynamic_cast<FileMpp*>(editor.ActiveTab());
    if (file && file->InsertNode(std::move(node))) {
        ResetEditorCursorBlink();
    }
}

inline std::unique_ptr<EditorNode> MakeMathFrac() {
    return std::make_unique<FracNode>(std::make_unique<LineNode>(), std::make_unique<LineNode>());
}

inline std::unique_ptr<EditorNode> MakeMathBinom() {
    return std::make_unique<FracNode>(
        std::make_unique<LineNode>(), std::make_unique<LineNode>(), true);
}

inline std::unique_ptr<EditorNode> MakeMathExpo() {
    return std::make_unique<ExpoNode>(std::make_unique<LineNode>());
}

inline std::unique_ptr<EditorNode> MakeMathSqrt() {
    return std::make_unique<SqrtNode>(nullptr, std::make_unique<LineNode>());
}

inline std::unique_ptr<EditorNode> MakeMathRoot() {
    return std::make_unique<SqrtNode>(std::make_unique<LineNode>(), std::make_unique<LineNode>());
}

// A 2x2 matrix in the given environment (matrix, pmatrix, bmatrix, ...).
inline std::function<std::unique_ptr<EditorNode>()> MakeMathMatrix(const char* environment) {
    return [environment]() -> std::unique_ptr<EditorNode> {
        std::vector<MatrixNode::Row> rows;
        for (int row = 0; row < 2; ++row) {
            MatrixNode::Row cells;
            cells.push_back(std::make_unique<LineNode>());
            cells.push_back(std::make_unique<LineNode>());
            rows.push_back(std::move(cells));
        }
        return std::make_unique<MatrixNode>(environment, std::move(rows));
    };
}

inline std::function<std::unique_ptr<EditorNode>()> MakeMathDelim(DelimNode::Kind kind) {
    return [kind]() -> std::unique_ptr<EditorNode> {
        return std::make_unique<DelimNode>(kind, std::make_unique<LineNode>());
    };
}

inline std::function<std::unique_ptr<EditorNode>()> MakeMathBigOp(BigOpNode::Kind kind) {
    return [kind]() -> std::unique_ptr<EditorNode> {
        return std::make_unique<BigOpNode>(kind, std::make_unique<LineNode>(),
                                           std::make_unique<LineNode>());
    };
}

// ⟨ ⟩ with two empty rows: a struct's fields, one per row.
inline std::unique_ptr<EditorNode> MakeMathStruct() {
    std::vector<MatrixNode::Row> rows;
    for (int row = 0; row < 2; ++row) {
        MatrixNode::Row cells;
        cells.push_back(std::make_unique<LineNode>());
        rows.push_back(std::move(cells));
    }
    return std::make_unique<MatrixNode>("angle", std::move(rows));
}

// A graph with axis labels "x" and "y" and one empty function.
inline std::unique_ptr<EditorNode> MakeMathGraph() {
    return std::make_unique<GraphNode>();
}

inline std::unique_ptr<EditorNode> MakeMathGraphPreview() {
    auto graph = std::make_unique<GraphNode>();
    graph->SetCompact(true);
    return graph;
}

// An empty 3x3 table; its "+" buttons add rows, columns and a header row.
inline std::unique_ptr<EditorNode> MakeMathTable() {
    return std::make_unique<TableNode>();
}

inline std::unique_ptr<EditorNode> MakeMathTablePreview() {
    auto table = std::make_unique<TableNode>();
    table->SetCompact(true);
    return table;
}

inline std::function<std::unique_ptr<EditorNode>()>
MakeMathGreek(GreekNode::GreekSymbolType symbol) {
    return
        [symbol]() -> std::unique_ptr<EditorNode> { return std::make_unique<GreekNode>(symbol); };
}

inline const std::vector<MathMenuItem>& MathMenuItems() {
    static const std::vector<MathMenuItem> items = [] {
        std::vector<MathMenuItem> list = {
            {"\\exp", MakeMathExpo},
            {"\\frac", MakeMathFrac},
            {"\\binom", MakeMathBinom},
            {"\\sqrt", MakeMathSqrt},
            {"\\sqrt[n]", MakeMathRoot},
            {"\\matrix", MakeMathMatrix("matrix")},
            {"\\pmatrix", MakeMathMatrix("pmatrix")},
            {"\\bmatrix", MakeMathMatrix("bmatrix")},
            {"\\vmatrix", MakeMathMatrix("vmatrix")},
            {"\\cases", MakeMathMatrix("cases")},
            {"\\struct", MakeMathStruct},
            {"\\sum", MakeMathBigOp(BigOpNode::Kind::SUM)},
            {"\\prod", MakeMathBigOp(BigOpNode::Kind::PRODUCT)},
            {"\\bigcup", MakeMathBigOp(BigOpNode::Kind::UNION)},
            {"\\bigcap", MakeMathBigOp(BigOpNode::Kind::INTERSECTION)},
            {"\\int", MakeMathBigOp(BigOpNode::Kind::INTEGRAL)},
            {"\\abs", MakeMathDelim(DelimNode::Kind::ABS)},
            {"\\floor", MakeMathDelim(DelimNode::Kind::FLOOR)},
            {"\\ceil", MakeMathDelim(DelimNode::Kind::CEIL)},
            {"\\norm", MakeMathDelim(DelimNode::Kind::NORM)},
            {"\\sub", [] () -> std::unique_ptr<EditorNode> {
                 return std::make_unique<SubNode>(std::make_unique<LineNode>());
             }},
            {"\\graph", MakeMathGraph, MakeMathGraphPreview},
            {"\\table", MakeMathTable, MakeMathTablePreview},
        };
        // Greek letters, named as in LaTeX (\alpha ... \omega).
        // Labels outlive both the menu entries' string_views and Clay's rendering pass.
        static std::vector<std::string> greekLabels;
        for (int i = GreekNode::GREEK_ALPHA; i <= GreekNode::GREEK_OMEGA; ++i) {
            const auto symbol = static_cast<GreekNode::GreekSymbolType>(i);
            greekLabels.push_back("\\" + std::string(GreekNode::SymbolName(symbol)));
        }
        for (int i = GreekNode::GREEK_ALPHA; i <= GreekNode::GREEK_OMEGA; ++i) {
            list.push_back({greekLabels[static_cast<std::size_t>(i)],
                            MakeMathGreek(static_cast<GreekNode::GreekSymbolType>(i))});
        }
        // Symbols (\in, \mathbb{R}, \leftarrow, ...), named by their LaTeX commands.
        static std::vector<std::string> symbolLabels;
        const auto symbols = SymbolNode::Symbols();
        for (const auto& symbol : symbols) {
            symbolLabels.push_back("\\" + std::string(symbol.name));
        }
        for (std::size_t i = 0; i < symbols.size(); ++i) {
            list.push_back({symbolLabels[i], [i]() -> std::unique_ptr<EditorNode> {
                                return std::make_unique<SymbolNode>(i);
                            }});
        }
        // \backslash: another name for ∖, which solves A⋅x = b (A ∖ b).
        // Typing \ twice inserts it too (see HandleMathMenuKeys).
        list.push_back({"\\backslash", [] () -> std::unique_ptr<EditorNode> {
                            return std::make_unique<SymbolNode>(*SymbolNode::IndexOf("setminus"));
                        }});
        return list;
    }();
    return items;
}

// Index in MathMenuItems() of the item labelled `label`, or SIZE_MAX.
inline std::size_t MathMenuItemIndex(std::string_view label) {
    const auto& items = MathMenuItems();
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].label == label) {
            return i;
        }
    }
    return SIZE_MAX;
}

// The preview node for MathMenuItems()[index], built once and kept for the
// program's lifetime so its Clay ids stay stable between frames (matrices
// size their rows from last frame's layout).
inline EditorNode* MathMenuPreview(std::size_t index) {
    static std::vector<std::unique_ptr<EditorNode>> previews = [] {
        std::vector<std::unique_ptr<EditorNode>> nodes;
        for (const MathMenuItem& item : MathMenuItems()) {
            const auto& create = item.createPreview ? item.createPreview : item.createNode;
            nodes.push_back(create ? create() : nullptr);
        }
        return nodes;
    }();
    return index < previews.size() ? previews[index].get() : nullptr;
}

// Insert a fresh copy of MathMenuItems()[index] into the active file.
inline void SelectMathMenuItem(Editor& editor,
                               std::size_t index) {
    const auto& items = MathMenuItems();
    if (index < items.size() && items[index].createNode) {
        InsertIntoActiveFile(editor, items[index].createNode());
    }
}
}  // namespace layout_internal
