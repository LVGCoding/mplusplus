#include "editor/FileMpp.h"
#include "editor/fileText.h"
#include "math/TextNode.h"
#include "parser/parser.h"
#include "ui/clay_renderer_raylib.h"
#include "ui/font.h"
#include "ui/layout_menu.h"
#include "ui/layout_panels.h"

#include <cmath>
#include <gtest/gtest.h>
#include <vector>

namespace {
// A synthetic font and a private Clay arena make layout tests independent of a graphics window.
// Restore the previous context before releasing the arena so later tests cannot access freed
// memory.
class LineLayoutTest : public ::testing::Test {
protected:
    std::vector<char> memory_;
    std::vector<std::string> errors_;
    Clay_Context* previousContext_ = nullptr;

    void SetUp() override {
        previousContext_ = Clay_GetCurrentContext();
        memory_.resize(Clay_MinMemorySize());
        Clay_Initialize(Clay_CreateArenaWithCapacityAndMemory(memory_.size(), memory_.data()),
                        {800, 600},
                        {[](Clay_ErrorData error) {
                             auto* errors = static_cast<std::vector<std::string>*>(error.userData);
                             errors->emplace_back(error.errorText.chars, error.errorText.length);
                         },
                         &errors_});
        Clay_SetMeasureTextFunction(
            [](Clay_StringSlice text, Clay_TextElementConfig* config, void*) -> Clay_Dimensions {
                return {text.length * config->fontSize * 0.5f, float(config->fontSize)};
            },
            nullptr);
    }

    void TearDown() override {
        Clay_SetCurrentContext(previousContext_);
    }

    Clay_RenderCommandArray LayoutFile(const FileBase& file) {
        Clay_BeginLayout();
        layout_internal::LayoutWorkspace(&file);
        auto commands = Clay_EndLayout(0);
        EXPECT_TRUE(errors_.empty());
        return commands;
    }

    void ExpectLineNumbers(Clay_RenderCommandArray commands,
                           std::size_t lineCount) {
        std::vector<std::string> labels;
        for (int32_t i = 0; i < commands.length; ++i) {
            const auto* command = Clay_RenderCommandArray_Get(&commands, i);
            if (command->commandType == CLAY_RENDER_COMMAND_TYPE_TEXT &&
                command->boundingBox.x == 10) {
                const auto& text = command->renderData.text.stringContents;
                labels.emplace_back(text.chars, text.length);
            }
        }
        ASSERT_EQ(labels.size(), lineCount);
        for (std::size_t line = 0; line < lineCount; ++line) {
            EXPECT_EQ(labels[line], std::to_string(line + 1));
        }
    }

    Clay_BoundingBox Row(const FileMpp& file,
                         std::size_t line) {
        const auto data = Clay_GetElementData(
            Clay_GetElementIdWithIndex(CLAY_STRING("MppRow"), static_cast<uint32_t>(line)));
        EXPECT_TRUE(data.found);
        EXPECT_NE(file.LineElementId(line), 0u);
        return data.boundingBox;
    }

    Clay_BoundingBox Label(std::size_t line) {
        const auto data = Clay_GetElementData(
            Clay_GetElementIdWithIndex(CLAY_STRING("GutterLine"), static_cast<uint32_t>(line)));
        EXPECT_TRUE(data.found);
        return data.boundingBox;
    }

    void ExpectHistoryMenu(const FileBase* file,
                           bool undoEnabled,
                           bool redoEnabled) {
        Clay_BeginLayout();
        CLAY(CLAY_ID("MenuTestRoot"),
             {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
            layout_internal::LayoutMenuBar();
            layout_internal::LayoutEditDropdown(file);
        }
        auto commands = Clay_EndLayout(0);
        bool foundUndo = false;
        bool foundRedo = false;
        bool foundPaste = false;
        for (int32_t i = 0; i < commands.length; ++i) {
            const auto* command = Clay_RenderCommandArray_Get(&commands, i);
            if (command->commandType != CLAY_RENDER_COMMAND_TYPE_TEXT) {
                continue;
            }
            const auto& text = command->renderData.text;
            const std::string_view label(text.stringContents.chars, text.stringContents.length);
            if (label != "Undo" && label != "Redo" && label != "Paste") {
                continue;
            }
            const bool enabled = label == "Undo" ? undoEnabled
                                 : label == "Redo" ? redoEnabled
                                                   : file != nullptr;
            const auto expected =
                enabled ? layout_internal::MENU_TEXT : Clay_Color{150, 150, 150, 255};
            EXPECT_FLOAT_EQ(text.textColor.r, expected.r);
            EXPECT_FLOAT_EQ(text.textColor.g, expected.g);
            EXPECT_FLOAT_EQ(text.textColor.b, expected.b);
            if (label == "Undo") {
                foundUndo = true;
            } else if (label == "Redo") {
                foundRedo = true;
            } else {
                foundPaste = true;
            }
        }
        EXPECT_TRUE(foundUndo);
        EXPECT_TRUE(foundRedo);
        EXPECT_TRUE(foundPaste);
        EXPECT_TRUE(errors_.empty());
    }
};
}  // namespace

TEST_F(LineLayoutTest,
       EditMenuReflectsBothFileTypesHistoryStacks) {
    ExpectHistoryMenu(nullptr, false, false);
    FileText text;
    FileMpp mpp;
    for (FileBase* file : {static_cast<FileBase*>(&text), static_cast<FileBase*>(&mpp)}) {
        ExpectHistoryMenu(file, false, false);
        if (file == &text) {
            ASSERT_TRUE(text.PasteText("hello"));
        } else {
            ASSERT_TRUE(mpp.PasteText("\\frac{a}{b}"));
        }
        ExpectHistoryMenu(file, true, false);
        ASSERT_TRUE(file->Undo());
        ExpectHistoryMenu(file, false, true);
        ASSERT_TRUE(file->Redo());
        ExpectHistoryMenu(file, true, false);
    }
}

TEST_F(LineLayoutTest,
       NumbersFollowTallRowsOnFirstFrameAndAfterResize) {
    FileMpp file;
    file.SetSource("plain\n\\frac{a}{b}\n\\sqrt[3]{x}\n"
                   "\\begin{matrix}a&b\\\\c&d\\end{matrix}\n\\alpha");
    ASSERT_EQ(file.LineCount(), 5u);
    ExpectLineNumbers(LayoutFile(file), 5);
    for (std::size_t line = 0; line < file.LineCount(); ++line) {
        EXPECT_FLOAT_EQ(Label(line).y, Row(file, line).y);
        EXPECT_FLOAT_EQ(Label(line).x, 10);
        if (line > 0) {
            const auto previous = Row(file, line - 1);
            EXPECT_FLOAT_EQ(Label(line).y, previous.y + previous.height);
        }
    }
    EXPECT_GT(Row(file, 1).height, editor_style::LINE_HEIGHT);
    EXPECT_GT(Row(file, 3).height, editor_style::LINE_HEIGHT);

    file.SetSource("\\frac{\\frac{a}{b}}{c}\nnext");
    ExpectLineNumbers(LayoutFile(file), 2);
    EXPECT_FLOAT_EQ(Label(1).y, Row(file, 0).y + Row(file, 0).height);
    file.SetSource("short\nnext");
    LayoutFile(file);
    EXPECT_FLOAT_EQ(Row(file, 0).height, editor_style::LINE_HEIGHT);
    EXPECT_FLOAT_EQ(Label(1).y - Label(0).y, editor_style::LINE_HEIGHT);
}

TEST_F(LineLayoutTest,
       MatrixDigitsStayAlignedAfterLineNumberMeasurementsAndZoom) {
    // Exercise the production measurement callback without a window or font atlas.
    GlyphInfo glyphs[95]{};
    for (int i = 0; i < 95; ++i) {
        glyphs[i].value = 32 + i;
        glyphs[i].advanceX = 10;
    }
    Font fonts[FONT_COUNT]{};
    for (auto& font : fonts) {
        font.baseSize = 20;
        font.glyphCount = 95;
        font.glyphs = glyphs;
    }
    Clay_SetMeasureTextFunction(ClayRaylibMeasureText, fonts);

    FileMpp file;
    for (int zoom : {0, 1, 1, -1, 0}) {
        file.ZoomText(zoom);
        // An empty document caches the gutter's "1" before the matrix is entered.
        file.SetSource("");
        LayoutFile(file);
        file.SetSource("print(\\begin{matrix}1&2\\\\3&4\\end{matrix})");
        for (int frame = 0; frame < 4; ++frame) {
            auto commands = LayoutFile(file);
            std::vector<Clay_BoundingBox> digits(4);
            int found = 0;
            for (int32_t i = 0; i < commands.length; ++i) {
                const auto* command = Clay_RenderCommandArray_Get(&commands, i);
                if (command->commandType != CLAY_RENDER_COMMAND_TYPE_TEXT ||
                    command->boundingBox.x <= 40) {
                    continue;
                }
                const auto& text = command->renderData.text.stringContents;
                if (text.length == 1 && text.chars[0] >= '1' && text.chars[0] <= '4') {
                    digits[text.chars[0] - '1'] = command->boundingBox;
                    ++found;
                }
            }
            ASSERT_EQ(found, 4);
            EXPECT_FLOAT_EQ(digits[0].y, digits[1].y);
            EXPECT_FLOAT_EQ(digits[2].y, digits[3].y);
            for (const auto& digit : digits) {
                EXPECT_FLOAT_EQ(digit.height, file.EditorFontSize());
            }
        }
    }
}

TEST_F(LineLayoutTest,
       EmptyRowsAndNestedNewlinesUseRenderedLineCount) {
    FileMpp file;
    file.SetSource("\n\\begin{matrix}a&b\\\\\nc&d\\end{matrix}\n\n");
    ASSERT_EQ(file.LineCount(), 4u);
    LayoutFile(file);
    for (std::size_t line = 0; line < file.LineCount(); ++line) {
        EXPECT_FLOAT_EQ(Label(line).y, Row(file, line).y);
    }
    FileMpp empty;
    EXPECT_EQ(empty.LineCount(), 1u);
    ExpectLineNumbers(LayoutFile(empty), 1);
    EXPECT_FLOAT_EQ(Label(0).y, Row(empty, 0).y);
}

TEST_F(LineLayoutTest,
       PlainTextKeepsFixedHeightGutter) {
    FileText file;
    file.text = "first\n\nthird";
    EXPECT_EQ(file.LineElementId(0), 0u);
    ExpectLineNumbers(LayoutFile(file), 3);
    EXPECT_TRUE(Clay_GetElementData(CLAY_ID("Gutter")).found);
}

TEST_F(LineLayoutTest,
       NumbersScrollWithTheirRows) {
    FileMpp file;
    std::string source;
    for (int line = 0; line < 30; ++line) {
        source += "\\frac{a}{b}\n";
    }
    file.SetSource(source);
    LayoutFile(file);
    auto scroll = Clay_GetScrollContainerData(CLAY_ID("Workspace"));
    EXPECT_TRUE(scroll.found);
    const float previousY = Row(file, 10).y;
    scroll.scrollPosition->y = -100;
    LayoutFile(file);
    EXPECT_FLOAT_EQ(Row(file, 10).y, previousY - 100);
    EXPECT_FLOAT_EQ(Label(10).y, Row(file, 10).y);
}

TEST_F(LineLayoutTest,
       ClickChoosesRenderedRowAndClampsToTextEnds) {
    FileMpp file;
    file.SetSource("wide text\n\\frac{a}{b}\n\nlast");
    LayoutFile(file);
    const TextMeasure measure = [](std::string_view text, float size) {
        return text.size() * size * 0.5f;
    };
    const auto last = Row(file, 3);
    ASSERT_TRUE(file.ClickAt(last.x + 1000, last.y + last.height / 2, &measure));
    EXPECT_EQ(file.cursorPos, (CursorPath{3, 0, 4}));
    ASSERT_TRUE(file.ClickAt(last.x - 100, last.y + last.height / 2, &measure));
    EXPECT_EQ(file.cursorPos, (CursorPath{3, 0, 0}));
    const auto empty = Row(file, 2);
    ASSERT_TRUE(file.ClickAt(empty.x + 100, empty.y + empty.height / 2, &measure));
    EXPECT_EQ(file.cursorPos, (CursorPath{2, 0, 0}));
    ASSERT_TRUE(file.ClickAt(last.x, last.y, &measure));
    EXPECT_EQ(file.cursorPos, (CursorPath{3, 0, 0}));
    ASSERT_TRUE(file.ClickAt(last.x + 1000, last.y + 1000, &measure));
    EXPECT_EQ(file.cursorPos, (CursorPath{3, 0, 4}));
    EXPECT_FALSE(file.modified);
}

TEST_F(LineLayoutTest,
       ClickEntersNestedSlotsAndUsesTheirFontSizes) {
    FileMpp file;
    file.SetSource("\\frac{abcd}{\\sqrt[xyz]{wxyz}}\n"
                   "\\begin{matrix}abcd&\\frac{efgh}{ijkl}\\\\mnop&\\sqrt{qrst}\\end{matrix}\n"
                   "{group}\\alpha tail\n\\frac{}{}");
    LayoutFile(file);
    const TextMeasure measure = [](std::string_view text, float size) {
        return text.size() * size * 0.5f;
    };
    const std::vector<CursorPath> positions = {
        {0, 1, 0, 0, 2},           // numerator
        {0, 1, 1, 1, 0, 0, 2},     // denominator's root index
        {0, 1, 1, 1, 1, 0, 2},     // denominator's root argument
        {1, 1, 0, 0, 0, 2},        // matrix upper left
        {1, 1, 0, 1, 1, 0, 0, 2},  // matrix upper right numerator
        {1, 1, 0, 1, 1, 1, 0, 2},  // matrix upper right denominator
        {1, 1, 1, 0, 0, 2},        // matrix lower left
        {1, 1, 1, 1, 1, 1, 0, 2},  // matrix lower right root
        {2, 1, 0, 2},              // bare group
        {2, 4, 2},                 // text after symbol
        {3, 1, 0, 0, 0},           // empty numerator
        {3, 1, 1, 0, 0},           // empty denominator
    };
    for (const auto& path : positions) {
        SCOPED_TRACE(::testing::PrintToString(path));
        std::size_t offset = 0;
        const auto* text = file.CursorText(path, &offset);
        ASSERT_NE(text, nullptr);
        const auto caret = text->CaretBox(offset, &measure);
        ASSERT_TRUE(caret);
        ASSERT_TRUE(file.ClickAt(caret->x, caret->y + caret->height / 2, &measure));
        EXPECT_EQ(file.cursorPos, path);
        EXPECT_EQ(file.selectionStart, path);
    }
}

TEST_F(LineLayoutTest,
       ClickUsesScrolledBoundsAndUtf8CharacterBoundaries) {
    FileMpp file;
    file.SetSource("aé日z\n" + std::string(30, '\n') + "\\frac{a}{b}\nlast");
    LayoutFile(file);
    const TextMeasure measure = [](std::string_view text, float size) {
        return text.size() * size * 0.5f;
    };
    const auto first = Row(file, 0);
    // A click within a multibyte character must choose one of its ends.
    ASSERT_TRUE(file.ClickAt(first.x + 2 * 9, first.y + first.height / 2, &measure));
    EXPECT_TRUE(file.cursorPos.back() == 1 || file.cursorPos.back() == 3);
    auto scroll = Clay_GetScrollContainerData(CLAY_ID("Workspace"));
    ASSERT_TRUE(scroll.found);
    scroll.scrollPosition->y = -200;
    scroll.scrollPosition->x = -10;
    LayoutFile(file);
    const auto last = Row(file, file.LineCount() - 1);
    ASSERT_TRUE(file.ClickAt(last.x + 18, last.y + last.height / 2, &measure));
    EXPECT_EQ(file.cursorPos, (CursorPath{file.LineCount() - 1, 0, 2}));
}

TEST_F(LineLayoutTest,
       ClickCancelsPendingDeleteAndMatrixInsertWheel) {
    FileMpp file;
    file.SetSource("\\frac{a}{b}\n\\begin{matrix}x\\end{matrix}");
    LayoutFile(file);
    file.MoveCursorTo({0, 2, 0});
    ASSERT_TRUE(file.PressKey(KEY_BACKSPACE, false, nullptr));
    ASSERT_TRUE(file.GetPendingDelete());
    const auto row = Row(file, 0);
    ASSERT_TRUE(file.ClickAt(row.x, row.y, nullptr));
    EXPECT_FALSE(file.GetPendingDelete());
    file.MoveCursorTo({1, 1, 0, 0, 0, 0});
    ASSERT_TRUE(file.PressKey(KEY_ENTER, false, nullptr));
    ASSERT_TRUE(file.GetInsertWheel());
    ASSERT_TRUE(file.ClickAt(row.x, row.y, nullptr));
    EXPECT_FALSE(file.GetInsertWheel());
    EXPECT_FALSE(file.modified);
}

TEST_F(LineLayoutTest,
       ClickOnSymbolChoosesTextOnEitherSide) {
    FileMpp file;
    file.SetSource("before\\alpha after");
    LayoutFile(file);
    const auto symbol = LastLayoutBounds(file.content[0]->GetChild(1)->GetClayId());
    ASSERT_TRUE(symbol);
    ASSERT_TRUE(
        file.ClickAt(symbol->x + symbol->width * 0.25f, symbol->y + symbol->height / 2, nullptr));
    EXPECT_EQ(file.cursorPos, (CursorPath{0, 0, 6}));
    ASSERT_TRUE(
        file.ClickAt(symbol->x + symbol->width * 0.75f, symbol->y + symbol->height / 2, nullptr));
    EXPECT_EQ(file.cursorPos, (CursorPath{0, 2, 0}));
}

TEST_F(LineLayoutTest,
       ClickBeforeFirstLayoutLeavesCursorAlone) {
    FileMpp file;
    const auto cursor = file.cursorPos;
    EXPECT_FALSE(file.ClickAt(100, 100, nullptr));
    EXPECT_EQ(file.cursorPos, cursor);
}

TEST_F(LineLayoutTest,
       ZoomKeepsMathRowsNumbersAndNestedClicksAligned) {
    FileMpp file;
    file.SetSource("abcd\n\\frac{abcd}{\\sqrt[xyz]{wxyz}}\n"
                   "\\begin{matrix}abcd&efgh\\\\ijkl&mnop\\end{matrix}\n");
    const auto source = file.ContentText();
    const auto version = file.ContentVersion();
    const TextMeasure measure = [](std::string_view text, float size) {
        return text.size() * size * 0.5f;
    };
    for (const int direction : {1, -1, 0}) {
        for (int step = 0; step < 20; ++step) {
            file.ZoomText(direction);
        }
        ExpectLineNumbers(LayoutFile(file), file.LineCount());
        EXPECT_FLOAT_EQ(Row(file, 0).height, file.EditorLineHeight());
        for (std::size_t line = 0; line < file.LineCount(); ++line) {
            EXPECT_FLOAT_EQ(Label(line).y, Row(file, line).y);
            EXPECT_FLOAT_EQ(Label(line).x, 10);
        }
        for (const CursorPath& path : {CursorPath{1, 1, 0, 0, 2},
                                      CursorPath{1, 1, 1, 1, 0, 0, 2},
                                      CursorPath{2, 1, 1, 1, 0, 2}}) {
            SCOPED_TRACE(::testing::PrintToString(path));
            std::size_t offset = 0;
            const auto* text = file.CursorText(path, &offset);
            ASSERT_NE(text, nullptr);
            const auto caret = text->CaretBox(offset, &measure);
            ASSERT_TRUE(caret);
            ASSERT_TRUE(file.ClickAt(caret->x, caret->y + caret->height / 2, &measure));
            EXPECT_EQ(file.cursorPos, path);
        }
    }
    EXPECT_EQ(file.ContentText(), source);
    EXPECT_EQ(file.ContentVersion(), version);
    EXPECT_FALSE(file.modified);
    EXPECT_FALSE(file.CanUndo());
}

TEST_F(LineLayoutTest,
       PlainTextZoomKeepsCursorAndGutterAlignedWithoutScalingPanels) {
    FileText file;
    file.text = "abcd\nabcd";
    file.cursorPos = file.selectionStart = 7;
    GlyphInfo glyph = {.value = '?', .advanceX = 10};
    Rectangle glyphRect = {0, 0, 10, 20};
    Font fonts[FONT_COUNT] = {};
    fonts[FONT_BODY] = {.baseSize = 20, .glyphCount = 1, .recs = &glyphRect, .glyphs = &glyph};
    for (const int direction : {1, -1, 0}) {
        for (int step = 0; step < 20; ++step) {
            file.ZoomText(direction);
        }
        Clay_BeginLayout();
        CLAY(CLAY_ID("ZoomTestRoot"),
             {.layout = {.sizing = {CLAY_SIZING_FIXED(800), CLAY_SIZING_FIXED(600)},
                         .layoutDirection = CLAY_TOP_TO_BOTTOM}}) {
            layout_internal::LayoutTitleBar(&file);
            layout_internal::LayoutWorkspace(&file);
            layout_internal::LayoutTerminal();
        }
        auto commands = Clay_EndLayout(0);
        const auto editor = Clay_GetElementData(CLAY_ID("Editor")).boundingBox;
        EditorView view;
        view.fonts = fonts;
        view.content = {editor.x, editor.y, editor.width, editor.height};
        const auto caret = file.CursorBounds(view);
        ASSERT_TRUE(caret);
        EXPECT_FLOAT_EQ(caret->x - editor.x, editor_style::PADDING + file.EditorFontSize());
        EXPECT_FLOAT_EQ(caret->y - editor.y, editor_style::PADDING + file.EditorLineHeight());
        EXPECT_FLOAT_EQ(caret->height, file.EditorLineHeight());
        bool foundDocument = false, foundGutter = false, foundTerminal = false, foundTitle = false;
        for (int32_t i = 0; i < commands.length; ++i) {
            const auto* command = Clay_RenderCommandArray_Get(&commands, i);
            if (command->commandType != CLAY_RENDER_COMMAND_TYPE_TEXT) {
                continue;
            }
            const auto& text = command->renderData.text;
            const std::string_view label(text.stringContents.chars, text.stringContents.length);
            if (label == "abcd" || label == "1") {
                EXPECT_EQ(text.fontSize, file.EditorFontSize());
                foundDocument |= label == "abcd";
                foundGutter |= label == "1";
            } else if (label == ">") {
                EXPECT_EQ(text.fontSize, editor_style::FONT_SIZE);
                foundTerminal = true;
            } else if (label == "M") {
                EXPECT_EQ(text.fontSize, 26);
                foundTitle = true;
            }
        }
        EXPECT_TRUE(foundDocument);
        EXPECT_TRUE(foundGutter);
        EXPECT_TRUE(foundTerminal);
        EXPECT_TRUE(foundTitle);
        EXPECT_TRUE(errors_.empty());
    }
}

TEST_F(LineLayoutTest,
       ZoomPreservesSelectionHistoryAndEachFilesSize) {
    FileText text;
    FileMpp math;
    for (FileBase* file : {static_cast<FileBase*>(&text), static_cast<FileBase*>(&math)}) {
        ASSERT_TRUE(file->PasteText("abcdef"));
        ASSERT_TRUE(file->Undo());
        const bool modified = file->modified;
        const auto selected = file->SelectedText();
        for (int step = 0; step < 30; ++step) {
            file->ZoomText(1);
        }
        EXPECT_EQ(file->EditorFontSize(), 40);
        EXPECT_FALSE(file->ZoomText(1));
        EXPECT_FALSE(file->CanUndo());
        EXPECT_TRUE(file->CanRedo());
        EXPECT_EQ(file->modified, modified);
        EXPECT_EQ(file->SelectedText(), selected);
        ASSERT_TRUE(file->Redo());
        for (int step = 0; step < 30; ++step) {
            file->ZoomText(-1);
        }
        EXPECT_EQ(file->EditorFontSize(), 10);
        EXPECT_FALSE(file->ZoomText(-1));
        EXPECT_TRUE(file->CanUndo());
        EXPECT_FALSE(file->CanRedo());
        EXPECT_TRUE(file->ZoomText(0));
        EXPECT_EQ(file->EditorFontSize(), editor_style::FONT_SIZE);
        EXPECT_EQ(file->EditorLineHeight(), editor_style::LINE_HEIGHT);
    }
    text.SelectAll();
    const auto selected = text.SelectedText();
    ASSERT_TRUE(text.ZoomText(1));
    EXPECT_EQ(text.SelectedText(), selected);
    EXPECT_EQ(math.EditorFontSize(), editor_style::FONT_SIZE);
}

TEST_F(LineLayoutTest,
       ZoomedFractionCursorUsesTheRenderedFontSize) {
    FileMpp file;
    file.SetSource("\\frac{abcd}{efgh}");
    file.ZoomText(1);  // 22 * 0.85 = 18.7, rendered as 18px
    file.MoveCursorTo({0, 1, 0, 0, 2});
    LayoutFile(file);
    GlyphInfo glyph = {.value = '?', .advanceX = 10};
    Rectangle glyphRect = {0, 0, 10, 20};
    Font fonts[FONT_COUNT] = {};
    fonts[FONT_BODY] = {.baseSize = 20, .glyphCount = 1, .recs = &glyphRect, .glyphs = &glyph};
    EditorView view;
    view.fonts = fonts;
    const auto* text = file.CursorText(file.cursorPos);
    ASSERT_NE(text, nullptr);
    const auto bounds = LastLayoutBounds(text->GetClayId());
    ASSERT_TRUE(bounds);
    const auto caret = file.CursorBounds(view);
    ASSERT_TRUE(caret);
    // The 2px caret is centered on the measured character boundary.
    EXPECT_FLOAT_EQ(caret->x, std::round(bounds->x + 18.0f - 1.0f));
}

TEST_F(LineLayoutTest,
       ZoomInvalidatesThePreviousPixelColumnForVerticalMovement) {
    FileText text;
    text.text = "abcd\nabcd\nabcd";
    text.cursorPos = text.selectionStart = 3;
    const TextBuffer::LineMeasure normal = [](std::string_view s) { return s.size() * 10.0f; };
    ASSERT_TRUE(text.PressKey(KEY_DOWN, false, &normal));
    for (int step = 0; step < 5; ++step) {
        text.ZoomText(1);
    }
    const TextBuffer::LineMeasure zoomed = [](std::string_view s) { return s.size() * 15.0f; };
    ASSERT_TRUE(text.PressKey(KEY_DOWN, false, &zoomed));
    EXPECT_EQ(text.cursorPos, 13u);

    FileMpp math;
    math.SetSource("abcd\nabcd\nabcd");
    math.MoveCursorTo({0, 0, 3});
    LayoutFile(math);
    const TextMeasure measure = [](std::string_view s, float size) { return s.size() * size * 0.5f; };
    ASSERT_TRUE(math.PressKey(KEY_DOWN, false, &measure));
    for (int step = 0; step < 5; ++step) {
        math.ZoomText(1);
    }
    LayoutFile(math);
    ASSERT_TRUE(math.PressKey(KEY_DOWN, false, &measure));
    EXPECT_EQ(math.cursorPos, (CursorPath{2, 0, 3}));
}
