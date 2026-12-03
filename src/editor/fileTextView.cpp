// Rendering and input for plain text files (FileText).
// Loading and saving live in fileText.cpp.

#include "clay.h"
#include "fileText.h"
#include "raylib.h"
#include "ui/clay_renderer_raylib.h"
#include "ui/font.h"

#include <algorithm>
#include <cmath>

using editor_style::PADDING;

namespace {
constexpr Clay_Color TEXT_COLOR = {20, 20, 20, 255};
constexpr float CURSOR_WIDTH = 2.0f;
constexpr Color CURSOR_COLOR = {20, 20, 20, 255};
constexpr Color SELECTION_COLOR = {65, 105, 168, 80};

// On-screen width of text[start, end) in the editor font.
float TextWidth(const std::string& text,
                std::size_t start,
                std::size_t end,
                Font font,
                uint16_t fontSize) {
    Clay_StringSlice slice = {.length = static_cast<int32_t>(end - start),
                              .chars = text.c_str() + start,
                              .baseChars = text.c_str()};
    Clay_TextElementConfig config = {.fontId = FONT_BODY, .fontSize = fontSize};
    return ClayRaylibMeasureText(slice, &config, &font).width;
}

// Top-left screen position of the file's cursor.
Vector2 PositionOf(const FileText& file,
                   const EditorView& view) {
    const auto& text = file.text;
    const auto position = std::min(file.cursorPos, text.size());
    const auto newline = position == 0 ? std::string::npos : text.rfind('\n', position - 1);
    const auto lineStart = newline == std::string::npos ? 0 : newline + 1;
    const auto row = std::count(text.begin(), text.begin() + position, '\n');
    return {view.content.x + PADDING +
                TextWidth(text, lineStart, position, view.fonts[FONT_BODY], file.EditorFontSize()),
            view.content.y + PADDING + row * file.EditorLineHeight()};
}
}  // namespace

// Layout 

void FileText::LayoutContent() const {
    // Clay borrows the text until the frame renders; document edits run before layout.
    Clay_String clayText = {.isStaticallyAllocated = false,
                            .length = static_cast<int32_t>(text.size()),
                            .chars = text.c_str()};
    CLAY_TEXT(clayText,
              {.textColor = TEXT_COLOR,
               .fontId = FONT_BODY,
               .fontSize = EditorFontSize(),
               .lineHeight = EditorLineHeight(),
               .wrapMode = CLAY_TEXT_WRAP_NEWLINES});
}

std::size_t FileText::LineCount() const {
    return static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n')) + 1;
}

// Drawing 

void FileText::DrawOverlay(const EditorView& view) const {
    if (view.viewport.width <= 0 || view.viewport.height <= 0) {
        return;
    }
    DrawSelection(view);
    DrawCursor(view);
}

void FileText::DrawSelection(const EditorView& view) const {
    const auto start = std::min({selectionStart, cursorPos, text.size()});
    const auto end = std::min(std::max(selectionStart, cursorPos), text.size());
    if (start == end) {
        return;
    }
    const Font font = view.fonts[FONT_BODY];
    BeginEditorClip(view);
    std::size_t lineStart = 0;
    std::size_t row = 0;
    while (lineStart < end) {
        const auto newline = text.find('\n', lineStart);
        const auto lineEnd = newline == std::string::npos ? text.size() : newline;
        const auto from = std::max(start, lineStart);
        const auto to = std::min(end, lineEnd);
        const float y = view.content.y + PADDING + row * EditorLineHeight();
        if (from <= to && y + EditorLineHeight() > view.viewport.y &&
            y < view.viewport.y + view.viewport.height) {
            const float x = view.content.x + PADDING +
                            TextWidth(text, lineStart, from, font, EditorFontSize());
            float width = TextWidth(text, from, to, font, EditorFontSize());
            // Give a selected newline (including blank lines) a visible highlight.
            if (newline != std::string::npos && end > newline) {
                width += EditorFontSize() / 2.0f;
            }
            if (width > 0) {
                DrawRectangleRec({x, y, width, float(EditorLineHeight())}, SELECTION_COLOR);
            }
        }
        if (newline == std::string::npos) {
            break;
        }
        lineStart = newline + 1;
        ++row;
    }
    EndScissorMode();
}

void FileText::DrawCursor(const EditorView& view) const {
    if (!view.cursorVisible) {
        return;
    }
    const Vector2 cursor = PositionOf(*this, view);
    BeginEditorClip(view);
    DrawRectangleRec({cursor.x, cursor.y, CURSOR_WIDTH, float(EditorLineHeight())}, CURSOR_COLOR);
    EndScissorMode();
}

std::optional<Rectangle> FileText::CursorBounds(const EditorView& view) const {
    const Vector2 cursor = PositionOf(*this, view);
    return Rectangle{cursor.x, cursor.y, CURSOR_WIDTH, float(EditorLineHeight())};
}

// Input 

bool FileText::ZoomText(int direction) {
    if (!Tab::ZoomText(direction)) {
        return false;
    }
    ResetVerticalGoal();
    return true;
}

bool FileText::HandleInput(const EditorView& view) {
    const auto previousCursor = cursorPos;
    const auto previousAnchor = selectionStart;

    const bool clicked = HandleMouse(view);
    const Font font = view.fonts[FONT_BODY];
    const LineMeasure measure = [font, size = EditorFontSize()](std::string_view piece) {
        return TextWidth(std::string(piece), 0, piece.size(), font, size);
    };
    const bool changed = HandleKeyboard(&measure);
    return clicked || changed || previousCursor != cursorPos || previousAnchor != selectionStart;
}

bool FileText::HandleMouse(const EditorView& view) {
    if (!view.acceptsMouse || !IsMouseButtonDown(MOUSE_LEFT_BUTTON)) {
        dragging_ = false;
        return false;
    }
    const Vector2 mouse = GetMousePosition();
    const bool clicked =
        IsMouseButtonPressed(MOUSE_LEFT_BUTTON) && CheckCollisionPointRec(mouse, view.viewport);
    int count = 1;
    if (clicked) {
        dragging_ = true;
        if (!IsKeyDown(KEY_LEFT_SHIFT) && !IsKeyDown(KEY_RIGHT_SHIFT)) {
            count = clicks_.Press(GetTime(), mouse.x, mouse.y);
        }
    }
    if (!dragging_) {
        return false;
    }

    // Find the line under the mouse, then the character boundary nearest to it.
    const int row = std::max(
        0, static_cast<int>(std::floor((mouse.y - view.content.y - PADDING) / EditorLineHeight())));
    std::size_t start = 0;
    for (int i = 0; i < row && start < text.size(); ++i) {
        const auto newline = text.find('\n', start);
        start = newline == std::string::npos ? text.size() : newline + 1;
    }
    const auto newline = text.find('\n', start);
    const auto end = newline == std::string::npos ? text.size() : newline;
    const float targetX = mouse.x - view.content.x - PADDING;
    const Font font = view.fonts[FONT_BODY];
    float x = 0;
    std::size_t position = start;
    while (position < end) {
        int bytes = 0;
        GetCodepointNext(text.c_str() + position, &bytes);
        const auto next = std::min(position + std::max(bytes, 1), end);
        const float width = TextWidth(text, position, next, font, EditorFontSize());
        if (targetX < x + width / 2) {
            break;
        }
        x += width;
        position = next;
    }

    cursorPos = position;
    if (clicked && !IsKeyDown(KEY_LEFT_SHIFT) && !IsKeyDown(KEY_RIGHT_SHIFT)) {
        selectionStart = position;
    }
    // A double click selects the word, a triple click the line (without its
    // line break); a drag after either would undo that, so it doesn't start one.
    if (count == 2) {
        const auto [begin, wordEnd] = WordAt(text, position);
        selectionStart = begin;
        cursorPos = wordEnd;
        dragging_ = false;
    } else if (count == 3) {
        selectionStart = start;
        cursorPos = end;
        dragging_ = false;
    }
    return clicked;
}
