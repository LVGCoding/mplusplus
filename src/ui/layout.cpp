// Public layout API (declared in layout.h).
// The pieces live in header-only layout_*.h files included below, so this
// stays the only translation unit and no build files need to change:
//   layout_common.h        shared includes
//   layout_style.h         colors and sizes
//   layout_state.h         UI state and request flags
//   layout_editor_view.h   EditorView for the active file
//   layout_icons.h         custom-drawn icons
//   layout_menu.h          menu bar, File, Edit, Insert, View and Run dropdowns
//   layout_math_menu.h     math popup (open/close, triggers, drawing)
//   layout_math_menu_items.h  math popup items and what each one does
//   layout_node_menus.h    graph/table popups and in-node buttons, in one place
//   layout_graph_menu.h    graph settings popup
//   layout_table_menu.h    table settings popup
//   layout_form.h          popup frame, placement and form fields for those
//   layout_tabs.h          file tab bar, switching/closing tabs
//   layout_panels.h        title bar, workspace, terminal
//   layout_unsaved_popup.h unsaved-changes modal
//   layout_actions.h       handling the requested actions

#include "layout_actions.h"
#include "layout_common.h"
#include "layout_compiler_setup.h"
#include "layout_editor_view.h"
#include "layout_math_menu.h"
#include "layout_menu.h"
#include "layout_node_menus.h"
#include "layout_panels.h"
#include "layout_state.h"
#include "layout_style.h"
#include "layout_tabs.h"
#include "layout_unsaved_popup.h"
#include "WheelScroll.h"
#include "shortcuts.h"

using namespace layout_internal;

bool IsLayoutModalOpen() {
    return unsavedChangesOpen || compilerSetupOpen;
}

// With FLAG_WINDOW_HIGHDPI on Windows, raylib reports the screen size in
// physical pixels once the window is maximized or fullscreen, but still draws
// scaled by the DPI factor. Laying out at that size makes the UI too big (by
// 25% at 125% scaling), pushing the bottom of it (the terminal) off-screen.
// The render size divided by the DPI scale is the real size, so use that
// instead of what main.cpp set. Runs every frame before Clay_BeginLayout.
static void UseDpiCorrectLayoutSize() {
    if (!IsWindowState(FLAG_WINDOW_HIGHDPI)) {
        return;
    }
    const Vector2 dpi = GetWindowScaleDPI();
    if (dpi.x <= 0 || dpi.y <= 0) {
        return;
    }
    Clay_SetLayoutDimensions({static_cast<float>(GetRenderWidth()) / dpi.x,
                              static_cast<float>(GetRenderHeight()) / dpi.y});
}

void UpdateLayoutScroll(float wheelX,
                        float wheelY,
                        float deltaTime,
                        bool cursorActivity) {
    UseDpiCorrectLayoutSize();
    constexpr float SCROLL_IDLE_DELAY = 0.15f;
    static float idleTime = SCROLL_IDLE_DELAY;
    static bool interrupted = false;

    // Trackpads deliver inertia as more wheel events, even with Clay drag scrolling disabled.
    if (wheelX != 0 || wheelY != 0) {
        idleTime = 0;
    } else {
        idleTime = std::min(idleTime + deltaTime, SCROLL_IDLE_DELAY);
    }
    if (cursorActivity && idleTime < SCROLL_IDLE_DELAY) {
        interrupted = true;
    }
    if (idleTime >= SCROLL_IDLE_DELAY) {
        interrupted = false;
    }
    const bool blocked = interrupted || IsLayoutModalOpen();
    // Accelerated, smoothed wheel scrolling (see WheelScroll.h). Typing or a
    // popup stops a scroll still under way, so the cursor stays in view.
    static WheelScroll scroller(EDITOR_LINE_HEIGHT);
    if (blocked || cursorActivity) {
        scroller.Stop();
    }
    const WheelScroll::Step step = blocked ? WheelScroll::Step{}
                                           : scroller.Update(wheelX, wheelY, GetTime(), deltaTime);
    // Clay moves 10 pixels per unit it is given.
    Clay_UpdateScrollContainers(false, Clay_Vector2{step.x / 10.0f, step.y / 10.0f}, deltaTime);
}

bool HandleActiveFileInput(Editor& editor,
                           Font* fonts) {
    if (IsLayoutModalOpen()) {
        // Don't let characters typed over the popup reach the editor later.
        while (GetCharPressed() > 0) {
        }
        return false;
    }
    Tab* file = editor.ActiveTab();
    if (!file) {
        return false;
    }
    const bool shortcutModifier = IsShortcutModifierDown();
    if (shortcutModifier && IsKeyPressed(KEY_S)) {
        // Share the Save button's deferred action, including its Save As dialog.
        saveRequested = true;
        fileMenuOpen = false;
        // Consume the shortcut so it cannot type into the document or math popup.
        while (GetCharPressed() > 0) {
        }
        return false;
    }
    const EditorView view = MakeEditorView(fonts);
    if (IsNodeMenuOpen()) {
        // A graph/table settings popup takes the keyboard while it is open.
        HandleNodeMenuKeys(fonts);
        return false;
    }
    if (mathMenuOpen) {
        // The math popup takes the keyboard while it is open.
        HandleMathMenuKeys(fonts);
        return false;
    }
    if (shortcutModifier && IsKeyPressed(KEY_R)) {
        // Use the menu's deferred Run action, including running a graph's source file.
        runRequested = true;
        CloseAllMenus();
        while (GetCharPressed() > 0) {
        }
        return false;
    }
    if (dynamic_cast<FileBase*>(file) && !IsAnyMenuOpen() && shortcutModifier) {
        const auto pressed = [](int key) { return IsKeyPressed(key) || IsKeyPressedRepeat(key); };
        const bool zoomIn = pressed(KEY_EQUAL) || pressed(KEY_KP_ADD);
        const bool zoomOut = pressed(KEY_MINUS) || pressed(KEY_KP_SUBTRACT);
        const bool reset = pressed(KEY_ZERO) || pressed(KEY_KP_0);
        if (zoomIn || zoomOut || reset) {
            // '=' also handles '+' with Shift on standard keyboards. Consume
            // typed characters even at the zoom limits so they cannot edit the file.
            const bool changed = file->ZoomText(reset ? 0 : zoomIn ? 1 : -1);
            while (GetCharPressed() > 0) {
            }
            if (changed) {
                ResetEditorCursorBlink();
            }
            return changed;  // re-layout and reveal the cursor at the new size
        }
    }
    bool activity = file->HandleInput(view);
    if (historyActivity) {
        historyActivity = false;
        activity = true;
    }
    CheckMathMenuKeyTriggers(*file, view);
    if (activity) {
        ResetEditorCursorBlink();
    }
    return activity;
}

bool ScrollEditorCursorIntoView(Editor& editor,
                                Font* fonts) {
    const Tab* file = editor.ActiveTab();
    auto scroll = Clay_GetScrollContainerData(CLAY_ID("Workspace"));
    const auto workspace = Clay_GetElementData(CLAY_ID("Workspace"));
    if (!file || !scroll.found || !workspace.found) {
        return false;
    }

    const auto cursorBounds = file->CursorBounds(MakeEditorView(fonts));
    if (!cursorBounds) {
        return false;
    }
    const Rectangle cursor = *cursorBounds;
    const float viewportTop = workspace.boundingBox.y + EDITOR_PADDING;
    const float viewportBottom =
        workspace.boundingBox.y + workspace.boundingBox.height - EDITOR_PADDING;
    float offset = scroll.scrollPosition->y;
    if (cursor.y + cursor.height > viewportBottom) {
        offset -= cursor.y + cursor.height - viewportBottom;
    } else if (cursor.y < viewportTop) {
        offset += viewportTop - cursor.y;
    }
    const float minimumOffset =
        std::min(0.0f, scroll.scrollContainerDimensions.height - scroll.contentDimensions.height);
    offset = std::clamp(offset, minimumOffset, 0.0f);

    const float viewportLeft = workspace.boundingBox.x + EDITOR_PADDING;
    const float viewportRight =
        workspace.boundingBox.x + workspace.boundingBox.width - EDITOR_PADDING - 2;
    float horizontalOffset = scroll.scrollPosition->x;
    if (cursor.x + cursor.width > viewportRight) {
        horizontalOffset -= cursor.x + cursor.width - viewportRight;
    } else if (cursor.x < viewportLeft) {
        horizontalOffset += viewportLeft - cursor.x;
    }
    horizontalOffset = std::clamp(
        horizontalOffset,
        std::min(0.0f, scroll.scrollContainerDimensions.width - scroll.contentDimensions.width),
        0.0f);
    if (offset == scroll.scrollPosition->y && horizontalOffset == scroll.scrollPosition->x) {
        return false;
    }
    scroll.scrollPosition->y = offset;
    scroll.scrollPosition->x = horizontalOffset;
    return true;
}

void Layout(Editor& editor) {
    const Tab* activeFile = editor.ActiveTab();
    if (!activeFile) {
        ResetEditorCursorBlink();
    }
    const auto* activeDocument = dynamic_cast<const FileBase*>(activeFile);
    const bool canSave = activeDocument && !activeDocument->path.empty();
    if (IsKeyPressed(KEY_ESCAPE) ||
        (IsMouseButtonPressed(MOUSE_LEFT_BUTTON) && !Clay_PointerOver(CLAY_ID("FileMenu")) &&
         !Clay_PointerOver(CLAY_ID("FileDropdown")))) {
        fileMenuOpen = false;
    }
    if (IsKeyPressed(KEY_ESCAPE) ||
        (IsMouseButtonPressed(MOUSE_LEFT_BUTTON) && !Clay_PointerOver(CLAY_ID("EditMenu")) &&
         !Clay_PointerOver(CLAY_ID("EditDropdown")))) {
        editMenuOpen = false;
    }
    if (IsKeyPressed(KEY_ESCAPE) ||
        (IsMouseButtonPressed(MOUSE_LEFT_BUTTON) && !Clay_PointerOver(CLAY_ID("InsertMenu")) &&
         !Clay_PointerOver(CLAY_ID("InsertDropdown")))) {
        insertMenuOpen = false;
    }
    if (IsKeyPressed(KEY_ESCAPE) ||
        (IsMouseButtonPressed(MOUSE_LEFT_BUTTON) && !Clay_PointerOver(CLAY_ID("ViewMenu")) &&
         !Clay_PointerOver(CLAY_ID("ViewDropdown")))) {
        viewMenuOpen = false;
    }
    if (IsKeyPressed(KEY_ESCAPE) ||
        (IsMouseButtonPressed(MOUSE_LEFT_BUTTON) && !Clay_PointerOver(CLAY_ID("RunMenu")) &&
         !Clay_PointerOver(CLAY_ID("RunDropdown")))) {
        runMenuOpen = false;
    }
    HandleMathMenuDismiss();
    UpdateNodeMenus();
    UpdateTerminalHeight();

    CLAY(CLAY_ID("Root"),
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                     .layoutDirection = CLAY_TOP_TO_BOTTOM},
          .backgroundColor = EDITOR_COLOR}) {
        LayoutTitleBar(activeFile);
        LayoutMenuBar();
        if (activeFile) {
            LayoutFileBar(editor);
        }
        if (fileMenuOpen) {
            LayoutFileDropdown(canSave);
        }
        if (editMenuOpen) {
            LayoutEditDropdown(activeFile);
        }
        if (insertMenuOpen) {
            LayoutInsertDropdown();
        }
        if (viewMenuOpen) {
            LayoutViewDropdown(activeDocument);
        }
        if (runMenuOpen) {
            LayoutRunDropdown(activeFile);
        }
        if (mathMenuOpen) {
            LayoutMathMenu();
        }
        LayoutNodeMenus();
        LayoutWorkspace(activeFile);
        LayoutTerminal();
        if (unsavedChangesOpen && activeFile) {
            UnsavedChangesPopup(*activeFile);
        }
        if (compilerSetupOpen) {
            LayoutCompilerSetup();
        }
    }
}

void ProcessLayoutActions(Editor& editor) {
    if (compilerSetupOpen) {
        ProcessCompilerSetup();
        return;
    }
    if (unsavedChangesOpen) {
        ProcessUnsavedChangesAction(editor);
        return;
    }
    ProcessTabRequests(editor);
    if (closeRequested) {
        ProcessCloseRequest(editor);
        return;
    }

    // Apply document mutations after rendering, when Clay no longer borrows their strings.
    ProcessHistoryRequests(editor);
    ProcessClipboardRequests(editor);
    ProcessZoomRequests(editor);
    ProcessRunRequest(editor);
    ProcessNodeMenus(editor);
    ProcessMathMenuSelection(editor);
    ProcessMathMenuTriggers();

    std::string error;
    ProcessNewRequest(editor, error);
    ProcessSaveRequest(editor, error);
    ProcessDocsRequest(editor, error);
    ProcessOpenRequest(editor, error);
    ProcessWarmup(editor);
    PrebuildWhileEditing(editor);
}

void DrawActiveFileOverlay(Editor& editor,
                           Font* fonts) {
    if (IsLayoutModalOpen() || IsAnyMenuOpen()) {
        return;
    }
    const Tab* file = editor.ActiveTab();
    if (!file) {
        return;
    }

    // Show the cursor solid for a moment after switching files.
    static const Tab* previousFile = nullptr;
    static std::filesystem::path previousPath;
    const auto* document = dynamic_cast<const FileBase*>(file);
    const std::filesystem::path path = document ? document->path : std::filesystem::path();
    if (previousFile != file || previousPath != path) {
        previousFile = file;
        previousPath = path;
        ResetEditorCursorBlink();
    }
    file->DrawOverlay(MakeEditorView(fonts));
}
