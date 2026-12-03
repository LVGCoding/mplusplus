#pragma once

// Line-number gutter layout for fixed-height text and dynamically sized math rows.

#include "layout_common.h"
#include "layout_style.h"

#include <vector>

namespace layout_internal {
inline float EditorGutterWidth(const Tab* file) {
    if (!file) {
        return GUTTER_WIDTH;
    }
    const auto digits = std::to_string(file->LineCount()).size();
    return std::max(GUTTER_WIDTH, 16.0f + digits * file->EditorFontSize() * 0.65f);
}

inline void LayoutRowLineNumbers(const Tab& file) {
    const auto fontSize = file.EditorFontSize();
    const auto lineHeight = file.EditorLineHeight();
    const float gutterWidth = EditorGutterWidth(&file);
    const std::size_t rowCount = file.LineCount();
    // Clay retains the label strings until rendering completes.
    static std::vector<std::string> labels;
    labels.resize(rowCount);
    for (std::size_t line = 0; line < rowCount; ++line) {
        labels[line] = std::to_string(line + 1);
    }
    for (std::size_t line = 0; line < rowCount; ++line) {
        const uint32_t rowId = file.LineElementId(line);
        // Attach to this frame's completed row, so even newly resized nodes line up
        // immediately.
        CLAY(CLAY_IDI("GutterLine", static_cast<uint32_t>(line)),
             {.layout = {.sizing = {CLAY_SIZING_FIXED(gutterWidth - 10),
                                    CLAY_SIZING_FIXED(float(lineHeight))}},
              .floating = {.offset = {10 - gutterWidth - EDITOR_PADDING, 0},
                           .parentId = rowId,
                           .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_TOP,
                                            .parent = CLAY_ATTACH_POINT_LEFT_TOP},
                           .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH,
                           .attachTo = CLAY_ATTACH_TO_ELEMENT_WITH_ID,
                           .clipTo = CLAY_CLIP_TO_ATTACHED_PARENT}}) {
            const Clay_String label = {.isStaticallyAllocated = false,
                                       .length = static_cast<int32_t>(labels[line].size()),
                                       .chars = labels[line].c_str()};
            CLAY_TEXT(label,
                      {.textColor = MENU_TEXT,
                       .fontId = FONT_BODY,
                       .fontSize = fontSize,
                       .lineHeight = lineHeight,
                       .wrapMode = CLAY_TEXT_WRAP_NONE});
        }
    }
}

inline void LayoutLineNumberGutter(const Tab* activeFile,
                                   bool variableLineHeight) {
    const auto fontSize = activeFile ? activeFile->EditorFontSize() : EDITOR_FONT_SIZE;
    const auto lineHeight = activeFile ? activeFile->EditorLineHeight() : EDITOR_LINE_HEIGHT;
    // Line-number gutter from the mockup (same font size/line height as the editor text)
    static std::string lineNumbers;
    lineNumbers.clear();
    const int lineCount = activeFile ? static_cast<int>(activeFile->LineCount()) : 0;
    for (int i = 1; i <= lineCount; ++i) {
        lineNumbers += std::to_string(i);
        if (i < lineCount) {
            lineNumbers += '\n';
        }
    }
    CLAY(CLAY_ID("Gutter"),
         {.layout = {.sizing = {CLAY_SIZING_FIXED(EditorGutterWidth(activeFile)),
                                CLAY_SIZING_GROW(
                                    variableLineHeight
                                        ? float(lineCount * lineHeight + EDITOR_PADDING)
                                        : 0)},
                     .padding = {10, 0, 6, 0}},
          .backgroundColor = GUTTER_COLOR}) {
        Clay_String numbersText = {.isStaticallyAllocated = false,
                                   .length = static_cast<int32_t>(lineNumbers.size()),
                                   .chars = lineNumbers.c_str()};
        if (lineCount > 0 && !variableLineHeight) {
            CLAY_TEXT(numbersText,
                      {.textColor = MENU_TEXT,
                       .fontId = FONT_BODY,
                       .fontSize = fontSize,
                       .lineHeight = lineHeight,
                       .wrapMode = CLAY_TEXT_WRAP_NEWLINES});
        }
    }
}
}  // namespace layout_internal
