#pragma once

// Menu bar (File / Edit / Insert / View / Run / Docs) and its dropdowns.

#include "layout_common.h"
#include "layout_icons.h"
#include "layout_state.h"
#include "layout_style.h"

#if defined(__APPLE__)
#define MENU_SHORTCUT(key) CLAY_STRING("Cmd+" key)
#else
#define MENU_SHORTCUT(key) CLAY_STRING("Ctrl+" key)
#endif

namespace layout_internal {
// One row of a menu-bar dropdown. Clicking it sets `requested` and closes
// the dropdown whose open flag is `menuOpen`.
inline void DropdownMenuItem(Clay_ElementId id,
                             Clay_String label,
                             bool enabled,
                             bool& requested,
                             bool& menuOpen,
                             Clay_String shortcut = {}) {
    CLAY(id,
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(24)},
                     .padding = {10, 16, 0, 0},
                     .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
          .backgroundColor =
              enabled && Clay_PointerOver(id) ? MENU_HOVER : Clay_Color{0, 0, 0, 0}}) {
        CLAY_TEXT(label,
                  {.textColor = enabled ? MENU_TEXT : Clay_Color{150, 150, 150, 255},
                   .fontId = FONT_BODY,
                   .fontSize = 18,
                   .wrapMode = CLAY_TEXT_WRAP_NONE});
        if (shortcut.length > 0) {
            CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_GROW(10), CLAY_SIZING_FIXED(0)}}}) {}
            CLAY_TEXT(shortcut,
                      {.textColor = enabled ? Clay_Color{110, 110, 110, 255}
                                            : Clay_Color{150, 150, 150, 255},
                       .fontId = FONT_BODY,
                       .fontSize = 14,
                       .wrapMode = CLAY_TEXT_WRAP_NONE});
        }
        if (enabled && !unsavedChangesOpen && Clay_Hovered() &&
            IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
            requested = true;
            menuOpen = false;
        }
    }
}

inline void FileMenuItem(Clay_ElementId id,
                         Clay_String label,
                         bool enabled,
                         bool& requested,
                         Clay_String shortcut = {}) {
    DropdownMenuItem(id, label, enabled, requested, fileMenuOpen, shortcut);
}

inline void InsertMenuItem(Clay_ElementId id,
                           Clay_String label,
                           bool enabled,
                           bool& requested,
                           Clay_String shortcut = {}) {
    DropdownMenuItem(id, label, enabled, requested, insertMenuOpen, shortcut);
}

inline void LayoutMenuBar() {
    constexpr bool SHOW_MENU_CHEVRONS = false;
    CLAY(CLAY_ID("MenuBar"),
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(36)},
                     .padding = {4, 4, 0, 0},
                     .childGap = 0,
                     .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
          .backgroundColor = MENU_BAR_COLOR}) {
        const Clay_String labels[] = {CLAY_STRING("File"),
                                      CLAY_STRING("Edit"),
                                      CLAY_STRING("Insert"),
                                      CLAY_STRING("View"),
                                      CLAY_STRING("Run"),
                                      CLAY_STRING("Docs")};
        const Clay_ElementId ids[] = {CLAY_ID("FileMenu"),
                                      CLAY_ID("EditMenu"),
                                      CLAY_ID("InsertMenu"),
                                      CLAY_ID("ViewMenu"),
                                      CLAY_ID("RunMenu"),
                                      CLAY_ID("DocsMenu")};
        for (int i = 0; i < 6; ++i) {
            CLAY(ids[i],
                 {.layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_GROW(0)},
                             .padding = {8, 8, 0, 0},
                             .childGap = 6,
                             .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                  .backgroundColor = Clay_PointerOver(ids[i]) || (i == 0 && fileMenuOpen) ||
                                             (i == 1 && editMenuOpen) ||
                                             (i == 2 && insertMenuOpen) || (i == 3 && viewMenuOpen) ||
                                             (i == 4 && runMenuOpen)
                                         ? MENU_HOVER
                                         : Clay_Color{0, 0, 0, 0}}) {
                CLAY_TEXT(labels[i],
                          {.textColor = MENU_TEXT,
                           .fontId = FONT_BODY,
                           .fontSize = 20,
                           .wrapMode = CLAY_TEXT_WRAP_NONE});
                if (SHOW_MENU_CHEVRONS && i < 5) {
                    CLAY(CLAY_IDI("MenuChevron", i),
                         {.layout = {.sizing = {CLAY_SIZING_FIXED(12), CLAY_SIZING_FIXED(12)}},
                          .custom = {.customData = &chevron}}) {}
                }
                if (i == 0 && !unsavedChangesOpen && Clay_Hovered() &&
                    IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
                    fileMenuOpen = !fileMenuOpen;
                }
                if (i == 1 && !unsavedChangesOpen && Clay_Hovered() &&
                    IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
                    editMenuOpen = !editMenuOpen;
                }
                if (i == 2 && !unsavedChangesOpen && Clay_Hovered() &&
                    IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
                    insertMenuOpen = !insertMenuOpen;
                }
                if (i == 3 && !unsavedChangesOpen && Clay_Hovered() &&
                    IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
                    viewMenuOpen = !viewMenuOpen;
                }
                if (i == 4 && !unsavedChangesOpen && Clay_Hovered() &&
                    IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
                    runMenuOpen = !runMenuOpen;
                }
                if (i == 5 && !unsavedChangesOpen && Clay_Hovered() &&
                    IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
                    docsRequested = true;
                    fileMenuOpen = false;
                }
            }
        }
    }
}

inline void LayoutFileDropdown(bool canSave) {
    CLAY(CLAY_ID("FileDropdown"),
         {.layout = {.sizing = {CLAY_SIZING_FIXED(200), CLAY_SIZING_FIT(0)},
                     .padding = {0, 0, 4, 4},
                     .layoutDirection = CLAY_TOP_TO_BOTTOM},
          .backgroundColor = DROPDOWN_COLOR,
          .floating = {.offset = {0, 0},
                       .parentId = CLAY_ID("FileMenu").id,
                       .zIndex = 1,
                       .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_TOP,
                                        .parent = CLAY_ATTACH_POINT_LEFT_BOTTOM},
                       .attachTo = CLAY_ATTACH_TO_ELEMENT_WITH_ID}}) {
        FileMenuItem(CLAY_ID("NewButton"), CLAY_STRING("New"), true, newRequested);
        FileMenuItem(CLAY_ID("OpenButton"), CLAY_STRING("Open File"), true, openRequested);
        FileMenuItem(CLAY_ID("SaveButton"), CLAY_STRING("Save File"), canSave, saveRequested,
                     MENU_SHORTCUT("S"));
    }
}

inline void LayoutEditDropdown(const Tab* file) {
    CLAY(CLAY_ID("EditDropdown"),
         {.layout = {.sizing = {CLAY_SIZING_FIXED(200), CLAY_SIZING_FIT(0)},
                     .padding = {0, 0, 4, 4},
                     .layoutDirection = CLAY_TOP_TO_BOTTOM},
          .backgroundColor = DROPDOWN_COLOR,
          .floating = {.offset = {0, 0},
                       .parentId = CLAY_ID("EditMenu").id,
                       .zIndex = 1,
                       .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_TOP,
                                        .parent = CLAY_ATTACH_POINT_LEFT_BOTTOM},
                       .attachTo = CLAY_ATTACH_TO_ELEMENT_WITH_ID}}) {
        DropdownMenuItem(CLAY_ID("UndoButton"),
                         CLAY_STRING("Undo"),
                         file && file->CanUndo(),
                         undoRequested,
                         editMenuOpen,
                         MENU_SHORTCUT("Z"));
#if defined(__APPLE__)
        const Clay_String redoShortcut = MENU_SHORTCUT("Shift+Z");
#else
        const Clay_String redoShortcut = MENU_SHORTCUT("Y");
#endif
        DropdownMenuItem(CLAY_ID("RedoButton"),
                         CLAY_STRING("Redo"),
                         file && file->CanRedo(),
                         redoRequested,
                         editMenuOpen,
                         redoShortcut);
        const bool hasSelection = file && file->HasSelection();
        // Query the clipboard only when Paste is requested. Polling here logs
        // a Cocoa/GLFW warning every frame when it has no readable text.
        const bool canPaste = dynamic_cast<const FileBase*>(file) != nullptr;
        DropdownMenuItem(
            CLAY_ID("CutButton"), CLAY_STRING("Cut"), hasSelection, cutRequested, editMenuOpen,
            MENU_SHORTCUT("X"));
        DropdownMenuItem(
            CLAY_ID("CopyButton"), CLAY_STRING("Copy"), hasSelection, copyRequested, editMenuOpen,
            MENU_SHORTCUT("C"));
        DropdownMenuItem(
            CLAY_ID("PasteButton"), CLAY_STRING("Paste"), canPaste, pasteRequested, editMenuOpen,
            MENU_SHORTCUT("V"));
    }
}

inline void LayoutInsertDropdown() {
    CLAY(CLAY_ID("InsertDropdown"),
         {.layout = {.sizing = {CLAY_SIZING_FIXED(200), CLAY_SIZING_FIT(0)},
                     .padding = {0, 0, 4, 4},
                     .layoutDirection = CLAY_TOP_TO_BOTTOM},
          .backgroundColor = DROPDOWN_COLOR,
          .floating = {.offset = {0, 0},
                       .parentId = CLAY_ID("InsertMenu").id,
                       .zIndex = 1,
                       .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_TOP,
                                        .parent = CLAY_ATTACH_POINT_LEFT_BOTTOM},
                       .attachTo = CLAY_ATTACH_TO_ELEMENT_WITH_ID}}) {
        // Each needs its own request flag in layout_state.h, handled in
        // ProcessLayoutActions (Math is handled in ProcessMathMenuTriggers).
        InsertMenuItem(CLAY_ID("InsertMathButton"), CLAY_STRING("Math"), true, insertMathRequested,
                       CLAY_STRING("\\"));
    }
}

inline void LayoutViewDropdown(const FileBase* file) {
    CLAY(CLAY_ID("ViewDropdown"),
         {.layout = {.sizing = {CLAY_SIZING_FIXED(200), CLAY_SIZING_FIT(0)},
                     .padding = {0, 0, 4, 4},
                     .layoutDirection = CLAY_TOP_TO_BOTTOM},
          .backgroundColor = DROPDOWN_COLOR,
          .floating = {.offset = {0, 0},
                       .parentId = CLAY_ID("ViewMenu").id,
                       .zIndex = 1,
                       .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_TOP,
                                        .parent = CLAY_ATTACH_POINT_LEFT_BOTTOM},
                       .attachTo = CLAY_ATTACH_TO_ELEMENT_WITH_ID}}) {
        DropdownMenuItem(CLAY_ID("ZoomInButton"),
                         CLAY_STRING("Zoom In"),
                         file != nullptr,
                         zoomInRequested,
                         viewMenuOpen,
                         MENU_SHORTCUT("+"));
        DropdownMenuItem(CLAY_ID("ZoomOutButton"),
                         CLAY_STRING("Zoom Out"),
                         file != nullptr,
                         zoomOutRequested,
                         viewMenuOpen,
                         MENU_SHORTCUT("-"));
    }
}

// Run dropdown. Run -> Run sets runRequested and Run -> Stop sets
// stopRequested; ProcessRunRequest (layout_actions.h) handles both.
inline void LayoutRunDropdown(const Tab* file) {
    CLAY(CLAY_ID("RunDropdown"),
         {.layout = {.sizing = {CLAY_SIZING_FIXED(200), CLAY_SIZING_FIT(0)},
                     .padding = {0, 0, 4, 4},
                     .layoutDirection = CLAY_TOP_TO_BOTTOM},
          .backgroundColor = DROPDOWN_COLOR,
          .floating = {.offset = {0, 0},
                       .parentId = CLAY_ID("RunMenu").id,
                       .zIndex = 1,
                       .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_TOP,
                                        .parent = CLAY_ATTACH_POINT_LEFT_BOTTOM},
                       .attachTo = CLAY_ATTACH_TO_ELEMENT_WITH_ID}}) {
        DropdownMenuItem(
            CLAY_ID("RunButton"), CLAY_STRING("Run"), file != nullptr, runRequested, runMenuOpen,
            MENU_SHORTCUT("R"));
        DropdownMenuItem(
            CLAY_ID("StopButton"), CLAY_STRING("Stop"), runJob.Running(), stopRequested, runMenuOpen);
    }
}
}  // namespace layout_internal

#undef MENU_SHORTCUT
