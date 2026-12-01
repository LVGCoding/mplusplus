#pragma once

// Math popup: a scrollable list of math items (frac, sqrt, mat, ...).
//   - Items and what they do:  layout_math_menu_items.h
//   - Ways to open the popup:  the TRIGGERS sections below
//   - Size:                    MATH_MENU_* constants in layout_style.h

#include "layout_common.h"
#include "layout_icons.h"
#include "layout_math_menu_items.h"
#include "layout_state.h"
#include "layout_style.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace layout_internal {
// Scroll the item list back to the top (used when opening and when the search changes).
inline void ResetMathMenuScroll() {
    auto scroll = Clay_GetScrollContainerData(CLAY_ID("MathMenuList"));
    if (scroll.found) {
        *scroll.scrollPosition = {0, 0};
    }
}

// Scroll the item list just enough that `itemId` is fully visible.
// Uses last frame's layout, the same way ScrollEditorCursorIntoView does.
inline void ScrollMathMenuToItem(Clay_ElementId itemId) {
    auto scroll = Clay_GetScrollContainerData(CLAY_ID("MathMenuList"));
    const auto list = Clay_GetElementData(CLAY_ID("MathMenuList"));
    const auto item = Clay_GetElementData(itemId);
    if (!scroll.found || !list.found || !item.found) {
        return;
    }

    const float listTop = list.boundingBox.y;
    const float listBottom = listTop + list.boundingBox.height;
    const float itemTop = item.boundingBox.y;
    const float itemBottom = itemTop + item.boundingBox.height;

    float offset = scroll.scrollPosition->y;  // 0 at the top, negative when scrolled down
    if (itemTop < listTop) {
        offset += listTop - itemTop;  // row is above the view: scroll up
    } else if (itemBottom > listBottom) {
        offset -= itemBottom - listBottom;  // row is below the view: scroll down
    }
    const float minimumOffset =
        std::min(0.0f, scroll.scrollContainerDimensions.height - scroll.contentDimensions.height);
    scroll.scrollPosition->y = std::clamp(offset, minimumOffset, 0.0f);
}

// Open the popup with its top-left corner at `position` (window pixels).
// Every trigger goes through this, so new triggers only need to pick a position.
inline void OpenMathMenu(Clay_Vector2 position) {
    if (unsavedChangesOpen) {
        return;
    }
    CloseAllMenus();
    mathMenuOpen = true;
    mathMenuPosition = position;
    mathMenuItemRequested = SIZE_MAX;
    mathMenuSearch.Clear();
    mathMenuSelected = 0;
    ResetEditorCursorBlink();  // search-bar cursor starts solid
    // Start at the top of the list if it was scrolled before.
    ResetMathMenuScroll();
}

inline void CloseMathMenu() {
    mathMenuOpen = false;
    mathMenuItemRequested = SIZE_MAX;
    mathMenuSearch.Clear();
}

// Indices into MathMenuItems() matching the search text (case-insensitive,
// ignoring the leading backslash). Names starting with it come first.
inline std::vector<std::size_t> FilteredMathItems() {
    auto lower = [](std::string_view text) {
        std::string lowercaseText(text);
        for (char& character : lowercaseText) {
            character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
        }
        return lowercaseText;
    };
    const std::string query = lower(mathMenuSearch.Text());
    // An exact name comes first, so "in" picks \in (∈) before \int.
    std::vector<std::size_t> exactMatches;
    std::vector<std::size_t> prefixMatches;
    std::vector<std::size_t> substringMatches;
    const auto& items = MathMenuItems();
    for (std::size_t i = 0; i < items.size(); ++i) {
        std::string name = lower(items[i].label);
        if (!name.empty() && name[0] == '\\') {
            name.erase(0, 1);
        }
        const auto at = name.find(query);
        if (name == query) {
            exactMatches.push_back(i);
        } else if (at == 0) {
            prefixMatches.push_back(i);
        } else if (at != std::string::npos) {
            substringMatches.push_back(i);
        }
    }
    exactMatches.insert(exactMatches.end(), prefixMatches.begin(), prefixMatches.end());
    exactMatches.insert(exactMatches.end(), substringMatches.begin(), substringMatches.end());
    return exactMatches;
}

// Position just below an element from the last layout (e.g. a menu-bar button).
inline Clay_Vector2 PositionBelow(Clay_ElementId id) {
    const auto element = Clay_GetElementData(id);
    if (!element.found) {
        return {0, 0};
    }
    return {element.boundingBox.x, element.boundingBox.y + element.boundingBox.height};
}

// UI triggers
inline void ProcessMathMenuTriggers() {
    // Trigger: Insert -> Math. Opens just below the Insert menu button.
    if (insertMathRequested) {
        insertMathRequested = false;
        OpenMathMenu(PositionBelow(CLAY_ID("InsertMenu")));
    }
}

// Keyboard triggers. Called after the file has handled this frame's input.
inline void CheckMathMenuKeyTriggers(Tab& file,
                                     const EditorView& view) {
    // Trigger: typing a backslash in an M++ file. Opens just below the cursor.
    auto* mpp = dynamic_cast<FileMpp*>(&file);
    if (mpp && mpp->TakeMathMenuRequest()) {
        const auto cursor = file.CursorBounds(view);
        OpenMathMenu(cursor ? Clay_Vector2{cursor->x, cursor->y + cursor->height + 4}
                            : PositionBelow(CLAY_ID("InsertMenu")));
    }
}

// Keyboard and mouse while the popup is open; the editor gets no input then.
// The search bar is a TextInput, so it edits like the text editor (cursor
// keys, selection, undo, clipboard). Up/Down choose, Enter/Tab insert, and
// Backspace on an empty search closes the popup (like deleting the backslash).
inline void HandleMathMenuKeys(Font* fonts) {
    if (!mathMenuOpen) {
        return;
    }
    if (mathMenuSearch.Text().empty() &&
        (IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE))) {
        CloseMathMenu();
        return;
    }
    mathMenuSearch.HandleMouse(fonts);
    // Item names have no spaces or backslashes. A second \ right after the
    // first inserts ∖ (A ∖ b solves A⋅x = b), like typing A \ b in MATLAB.
    bool backslash = false;
    const bool emptySearch = mathMenuSearch.Text().empty();
    const bool queryChanged = mathMenuSearch.HandleKeyboard([&](char32_t c) {
        if (c == U'\\' && emptySearch) {
            backslash = true;
        }
        return c != U' ' && c != U'\\';
    });
    if (backslash) {
        mathMenuItemRequested = MathMenuItemIndex("\\backslash");
        return;
    }
    // New search results start at the top, where the selection is.
    if (queryChanged) {
        mathMenuSelected = 0;
        ResetMathMenuScroll();
    }
    const auto filtered = FilteredMathItems();
    if (filtered.empty()) {
        return;
    }
    bool selectionMoved = false;
    if (IsKeyPressed(KEY_DOWN) || IsKeyPressedRepeat(KEY_DOWN)) {
        mathMenuSelected = (mathMenuSelected + 1) % filtered.size();
        selectionMoved = true;
    }
    if (IsKeyPressed(KEY_UP) || IsKeyPressedRepeat(KEY_UP)) {
        mathMenuSelected = (mathMenuSelected + filtered.size() - 1) % filtered.size();
        selectionMoved = true;
    }
    mathMenuSelected = std::min(mathMenuSelected, filtered.size() - 1);
    // Keep the selected row in view. Only on arrow keys, so the mouse wheel
    // can still scroll freely. Row IDs use the index into MathMenuItems().
    if (selectionMoved) {
        ScrollMathMenuToItem(
            CLAY_IDI("MathMenuItem", static_cast<uint32_t>(filtered[mathMenuSelected])));
    }
    if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_TAB)) {
        mathMenuItemRequested = filtered[mathMenuSelected];
    }
}

// Close on Escape or a click anywhere outside the popup.
// Called at the start of Layout(), using last frame's hover data.
inline void HandleMathMenuDismiss() {
    if (!mathMenuOpen) {
        return;
    }
    if (IsKeyPressed(KEY_ESCAPE) ||
        (IsMouseButtonPressed(MOUSE_LEFT_BUTTON) && !Clay_PointerOver(CLAY_ID("MathMenuPopup")))) {
        CloseMathMenu();
    }
}

// Run the clicked item's action (after rendering), then close the popup.
inline void ProcessMathMenuSelection(Editor& editor) {
    if (mathMenuItemRequested == SIZE_MAX) {
        return;
    }
    const std::size_t index = mathMenuItemRequested;
    mathMenuItemRequested = SIZE_MAX;
    SelectMathMenuItem(editor, index);
    CloseMathMenu();
}

inline void MathMenuButton(const MathMenuItem& item,
                           std::size_t index,
                           bool selected) {
    const Clay_ElementId id = CLAY_IDI("MathMenuItem", static_cast<uint32_t>(index));
    CLAY(id,
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(MATH_MENU_ITEM_HEIGHT)},
                     .padding = {12, 12, 4, 4},
                     .childGap = 12,
                     .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
          .backgroundColor = selected || Clay_PointerOver(id) ? MENU_HOVER : Clay_Color{0, 0, 0, 0},
          .cornerRadius = CLAY_CORNER_RADIUS(6)}) {
        Clay_String label = {.isStaticallyAllocated = false,
                             .length = static_cast<int32_t>(item.label.size()),
                             .chars = item.label.data()};
        CLAY_TEXT(label,
                  {.textColor = MENU_TEXT,
                   .fontId = FONT_BODY,
                   .fontSize = MATH_MENU_FONT_SIZE,
                   .wrapMode = CLAY_TEXT_WRAP_NONE});
        // Spacer pushes the preview to the right edge of the row.
        CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}}}) {}
        // Rendered preview of the node this item inserts.
        if (EditorNode* preview = MathMenuPreview(index)) {
            RenderContext context;
            context.fontSize = MATH_MENU_PREVIEW_FONT_SIZE;
            preview->Render(context);
        }
        if (!unsavedChangesOpen && Clay_Hovered() && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
            mathMenuItemRequested = index;
        }
    }
}

// Search bar: the magnifier icon and the search text box.
inline void MathMenuSearchBar() {
    CLAY(CLAY_ID("MathMenuSearch"),
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(MATH_MENU_SEARCH_HEIGHT)},
                     .padding = {10, 10, 0, 0},
                     .childGap = 8,
                     .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
          .backgroundColor = {255, 255, 255, 255},
          .cornerRadius = CLAY_CORNER_RADIUS(8),
          .border = {.color = {190, 190, 190, 255}, .width = CLAY_BORDER_ALL(1)}}) {
        CLAY(CLAY_ID("MathMenuSearchIcon"),
             {.layout = {.sizing = {CLAY_SIZING_FIXED(16), CLAY_SIZING_FIXED(16)}},
              .custom = {.customData = &searchIcon}}) {}
        TextInput::Style style;
        style.fontSize = 18;
        style.textColor = MENU_TEXT;
        style.cursorColor = MENU_TEXT;
        style.placeholder = "Search...";
        style.zIndex = 6;  // above the popup (5)
        mathMenuSearch.Layout(style);
    }
}

inline void LayoutMathMenu() {
    // Outer window: rounded, holds the fixed search bar and the scrolling list.
    CLAY(CLAY_ID("MathMenuPopup"),
         {.layout = {.sizing = {CLAY_SIZING_FIXED(MATH_MENU_WIDTH), CLAY_SIZING_FIT(0)},
                     .padding = CLAY_PADDING_ALL(10),
                     .childGap = 8,
                     .layoutDirection = CLAY_TOP_TO_BOTTOM},
          .backgroundColor = {250, 250, 250, 255},
          .cornerRadius = CLAY_CORNER_RADIUS(MATH_MENU_CORNER_RADIUS),
          .floating = {.offset = mathMenuPosition, .zIndex = 5, .attachTo = CLAY_ATTACH_TO_ROOT},
          .border = {.color = {160, 160, 160, 255}, .width = CLAY_BORDER_ALL(1)}}) {
        MathMenuSearchBar();

        // Item list: scrolls vertically (mouse wheel / trackpad) when items overflow.
        CLAY(CLAY_ID("MathMenuList"),
             {.layout = {.sizing = {CLAY_SIZING_GROW(0),
                                    CLAY_SIZING_FIT(0, MATH_MENU_LIST_MAX_HEIGHT)},
                         .childGap = 2,
                         .layoutDirection = CLAY_TOP_TO_BOTTOM},
              .clip = {.vertical = true, .childOffset = Clay_GetScrollOffset()}}) {
            const auto& items = MathMenuItems();
            const auto filtered = FilteredMathItems();
            for (std::size_t i = 0; i < filtered.size(); ++i) {
                MathMenuButton(items[filtered[i]], filtered[i], i == mathMenuSelected);
            }
            if (filtered.empty()) {
                CLAY_TEXT(CLAY_STRING("No matches"),
                          {.textColor = {150, 150, 150, 255},
                           .fontId = FONT_BODY,
                           .fontSize = MATH_MENU_FONT_SIZE,
                           .wrapMode = CLAY_TEXT_WRAP_NONE});
            }
        }
    }
}
}  // namespace layout_internal
