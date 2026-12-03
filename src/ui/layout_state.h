#pragma once

#include "run/Driver.h"
#include "ui/TextInput.h"

// UI state shared between building the layout and processing its actions.
// Clicks only set request flags here; ProcessLayoutActions acts on them later.

#include "layout_common.h"

#include <string>
#include <vector>

namespace layout_internal {
inline bool newRequested = false;
inline bool openRequested = false;
inline bool docsRequested = false;
inline bool saveRequested = false;
inline bool undoRequested = false;
inline bool redoRequested = false;
// Edit -> Cut / Copy / Paste clicked this frame.
inline bool cutRequested = false;
inline bool copyRequested = false;
inline bool pasteRequested = false;
// Menu actions (undo/redo, cut/paste, zoom) need a fresh layout before revealing the cursor.
inline bool historyActivity = false;
inline bool closeRequested = false;
// Tab index the user clicked to activate or close this frame (if any).
inline std::size_t selectTabRequested = SIZE_MAX;
inline std::size_t closeTabRequested = SIZE_MAX;
// Remember each open file's editor scroll position so switching tabs restores it.
inline std::unordered_map<const Tab*, Clay_Vector2> tabScroll;

// Order of the tabs as shown in the tab bar. The Editor keeps its own
// order; this one only changes when the user drags a tab.
inline std::vector<const Tab*> tabOrder;
// Tab being dragged (pressed and still held), and whether it has moved far
// enough to count as a drag rather than a click.
inline const Tab* draggedTab = nullptr;
inline float tabDragStartX = 0;
inline bool tabDragMoved = false;
// Where along the tab the mouse grabbed it, so the drag preview keeps that spot under the mouse.
inline float tabDragGrabOffset = 0;

// Terminal panel height, changed by dragging the bar along its top edge.
inline float terminalHeight = 140;
inline bool terminalResizing = false;
inline float terminalResizeStartY = 0;
inline float terminalResizeStartHeight = 0;
inline bool fileMenuOpen = false;
inline bool editMenuOpen = false;
inline bool unsavedChangesOpen = false;
inline bool compilerSetupOpen = false;
enum class CompilerSetupAction { NONE, CHOOSE, RETRY, HELP, CANCEL };
inline CompilerSetupAction compilerSetupAction = CompilerSetupAction::NONE;
inline std::string compilerSetupError;
enum class CloseAction { NONE, SAVE, DISCARD, CANCEL };
inline CloseAction closeAction = CloseAction::NONE;
inline std::string closeError;

// Insert dropdown in the menu bar.
inline bool insertMenuOpen = false;
// Insert -> Math was clicked this frame; opened in ProcessLayoutActions.
inline bool insertMathRequested = false;

// View dropdown and its document text zoom actions.
inline bool viewMenuOpen = false;
inline bool zoomInRequested = false;
inline bool zoomOutRequested = false;

// Run dropdown in the menu bar.
inline bool runMenuOpen = false;
// Run -> Run / Run -> Stop was clicked this frame; handled in ProcessRunRequest.
inline bool runRequested = false;
inline bool stopRequested = false;
// Compiles and runs documents in the background (src/run/Driver.h).
inline run::Job runJob;
// Precompiles the math libraries once a document is open (ProcessWarmup).
inline run::Warmup mathWarmup;
// Compiles the active document in the background while it is edited
// (PrebuildWhileEditing): the edit waited on, and the version last compiled.
inline run::Prebuild programBuild;
inline const Tab* unbuiltFile = nullptr;
inline std::uint64_t unbuiltVersion = 0;
inline double unbuiltSince = 0;
inline const Tab* builtFile = nullptr;
inline std::uint64_t builtVersion = 0;
// Lines shown in the terminal panel, e.g. the output of the last run.
inline std::vector<run::OutputLine> terminalOutput;
// The document the terminal's errors are about (the one last run), and its
// version then. Check it is still open (FileIndex) before using it.
inline const Tab* terminalFile = nullptr;
inline std::uint64_t terminalFileVersion = 0;
// Where the running program can stop with an error (Translation::locations).
inline std::vector<lang::SourceRef> runLocations;
// Terminal line clicked this frame (it has a source to jump to), if any.
inline std::size_t terminalJumpRequested = SIZE_MAX;
// Checking documents while they are edited (FileMpp::checkWhileEditing):
// the content version each was last checked at, and the edit waited on.
inline std::unordered_map<const Tab*, std::uint64_t> checkedVersions;
inline const Tab* uncheckedFile = nullptr;
inline std::uint64_t uncheckedVersion = 0;
inline double uncheckedSince = 0;
// Frames left in which the terminal scrolls to its last line (new output
// is laid out a frame after it arrives, so this is more than one).
inline int terminalScrollToEnd = 0;

// Math popup (see layout_math_menu.h / layout_math_menu_items.h).
inline bool mathMenuOpen = false;
// Window position of the popup's top-left corner, set by OpenMathMenu.
inline Clay_Vector2 mathMenuPosition = {0, 0};
// Index of the math item clicked this frame (if any); run after rendering.
inline std::size_t mathMenuItemRequested = SIZE_MAX;
// The popup's search bar: what has been typed after the backslash.
inline TextInput mathMenuSearch{"MathMenuSearchInput"};
// Highlighted entry in the filtered list, moved with Up/Down.
inline std::size_t mathMenuSelected = 0;

// Settings popups for graphs and tables; the rest of their state is in
// layout_graph_menu.h and layout_table_menu.h.
inline bool graphMenuOpen = false;
inline bool tableMenuOpen = false;

// True while any dropdown/popup menu is open (editor mouse input is paused).
inline bool IsAnyMenuOpen() {
    return fileMenuOpen || editMenuOpen || insertMenuOpen || viewMenuOpen || runMenuOpen ||
           mathMenuOpen || graphMenuOpen || tableMenuOpen || compilerSetupOpen;
}

inline void CloseAllMenus() {
    fileMenuOpen = false;
    editMenuOpen = false;
    insertMenuOpen = false;
    viewMenuOpen = false;
    runMenuOpen = false;
    mathMenuOpen = false;
    graphMenuOpen = false;
    tableMenuOpen = false;
}

inline double lastCursorActivity = 0;

inline void ResetEditorCursorBlink() {
    lastCursorActivity = GetTime();
}
}  // namespace layout_internal
