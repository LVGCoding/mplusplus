#pragma once

#include "layout_common.h"
#include "layout_state.h"
#include "layout_style.h"
#include "run/Toolchain.h"

namespace layout_internal {
inline void CompilerSetupButton(Clay_ElementId id,
                                 Clay_String label,
                                 CompilerSetupAction action) {
    CLAY(id,
         {.layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(32)},
                     .padding = {10, 10, 0, 0},
                     .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
          .backgroundColor = Clay_PointerOver(id) ? MENU_HOVER : DROPDOWN_COLOR,
          .cornerRadius = CLAY_CORNER_RADIUS(4)}) {
        CLAY_TEXT(label, {.textColor = MENU_TEXT, .fontId = FONT_BODY, .fontSize = 16});
        if (Clay_Hovered() && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
            compilerSetupAction = action;
        }
    }
}

inline void LayoutCompilerSetup() {
    if (IsKeyPressed(KEY_ESCAPE)) {
        compilerSetupAction = CompilerSetupAction::CANCEL;
    }
    CLAY(CLAY_ID("CompilerSetupOverlay"),
         {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                     .padding = CLAY_PADDING_ALL(24),
                     .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
          .backgroundColor = {0, 0, 0, 120},
          .floating = {.zIndex = 50, .attachTo = CLAY_ATTACH_TO_ROOT}}) {
        CLAY(CLAY_ID("CompilerSetupPopup"),
             {.layout = {.sizing = {CLAY_SIZING_GROW(0, 620), CLAY_SIZING_FIT(0)},
                         .padding = CLAY_PADDING_ALL(24),
                         .childGap = 16,
                         .layoutDirection = CLAY_TOP_TO_BOTTOM},
              .backgroundColor = {250, 250, 250, 255},
              .cornerRadius = CLAY_CORNER_RADIUS(8)}) {
            CLAY_TEXT(CLAY_STRING("Set up Run"),
                      {.textColor = MENU_TEXT, .fontId = FONT_BOLD, .fontSize = 22});
            CLAY_TEXT(CLAY_STRING("M++ needs a C++20 compiler to run documents. "
                                  "No supported compiler was found. Choose an installed "
                                  "compiler, or install one and retry."),
                      {.textColor = MENU_TEXT, .fontId = FONT_BODY, .fontSize = 18});
#if defined(__APPLE__)
            const auto hint = CLAY_STRING("On macOS, install Apple's Command Line Tools with "
                                          "xcode-select --install. You can also select clang++.");
#elif defined(_WIN32)
            const auto hint = CLAY_STRING("On Windows, install MinGW-w64 or w64devkit, "
                                          "then select its bin/g++.exe.");
#else
            const auto hint = CLAY_STRING("Install g++ or clang++ with your system's package manager, "
                                          "then retry or select the compiler executable.");
#endif
            CLAY_TEXT(hint, {.textColor = FORM_MUTED_COLOR, .fontId = FONT_BODY, .fontSize = 16});
            if (!compilerSetupError.empty()) {
                const Clay_String error = {.isStaticallyAllocated = false,
                                           .length = static_cast<int32_t>(compilerSetupError.size()),
                                           .chars = compilerSetupError.c_str()};
                CLAY_TEXT(error, {.textColor = FORM_ERROR_COLOR, .fontId = FONT_BODY, .fontSize = 16});
            }
            CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                                    .childGap = 8}}) {
                CompilerSetupButton(CLAY_ID("ChooseCompiler"), CLAY_STRING("Choose compiler"),
                                    CompilerSetupAction::CHOOSE);
                CompilerSetupButton(CLAY_ID("RetryCompiler"), CLAY_STRING("Retry"),
                                    CompilerSetupAction::RETRY);
            }
            CLAY_AUTO_ID({.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                                    .childGap = 8}}) {
                CompilerSetupButton(CLAY_ID("CompilerInstallHelp"), CLAY_STRING("Installation help"),
                                    CompilerSetupAction::HELP);
                CompilerSetupButton(CLAY_ID("CancelCompilerSetup"), CLAY_STRING("Cancel"),
                                    CompilerSetupAction::CANCEL);
            }
        }
    }
}

inline void ProcessCompilerSetup() {
    const auto action = compilerSetupAction;
    compilerSetupAction = CompilerSetupAction::NONE;
    if (action == CompilerSetupAction::CANCEL) {
        compilerSetupOpen = false;
    } else if (action == CompilerSetupAction::HELP) {
#if defined(__APPLE__)
        OpenURL("https://developer.apple.com/xcode/resources/");
#elif defined(_WIN32)
        OpenURL("https://github.com/skeeto/w64devkit/releases");
#else
        OpenURL("https://gcc.gnu.org/install/");
#endif
    } else if (action == CompilerSetupAction::RETRY) {
        compilerSetupOpen = false;
        runRequested = true;
    } else if (action == CompilerSetupAction::CHOOSE) {
        compilerSetupError.clear();
        const auto compiler = ShowOpenFileDialog(compilerSetupError);
        if (compiler && run::SaveCompiler(*compiler, compilerSetupError)) {
            compilerSetupOpen = false;
            runRequested = true;
        }
    }
}
}  // namespace layout_internal
