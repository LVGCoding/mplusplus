#include "clay.h"
#include "defer.h"
#include "editor/editor.h"
#include "platform/AppPaths.h"
#include "run/Driver.h"
#include "run/Toolchain.h"
#include "raylib.h"
#include "ui/clay_renderer_raylib.h"
#include "ui/font.h"
#include "ui/layout.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

static void HandleClayError(Clay_ErrorData error) {
    std::fprintf(stderr, "Clay Error: %.*s\n", error.errorText.length, error.errorText.chars);
}

// Release CI runs this from an unrelated directory, without opening a window.
static int CheckPortablePackage() {
    const auto resources = app_paths::ResourceDir();
    for (const auto* relative : {"assets/icon/mpp.png", "assets/font/LiberationSans-Regular.ttf",
                                "assets/font/LiberationSans-Bold.ttf",
                                "assets/font/NotoSansMath-Regular.ttf", "assets/doc/help.mpp",
                                "runtime/include/mpp/mpp.hpp", "runtime/include/Eigen/Core",
                                "runtime/include/boost/math/distributions/normal.hpp"}) {
        if (!std::filesystem::is_regular_file(resources / relative)) {
            std::fprintf(stderr, "Missing packaged resource: %s\n", relative);
            return 1;
        }
    }
    run::Job job;
    job.Start(R"(#include <mpp/mpp.hpp>
        int main() { return mpp::run([] {
            Eigen::Matrix2d a{{2, 0}, {0, 4}};
            boost::math::normal_distribution<double> n(0, 1);
            mpp::print(a.determinant(), " ", boost::math::cdf(n, 0.0));
        }); })");
    job.Wait();
    bool expectedOutput = false;
    bool failed = false;
    for (const auto& line : job.TakeOutput()) {
        std::fprintf(stderr, "%s\n", line.text.c_str());
        expectedOutput |= line.kind == run::OutputLine::Kind::Output && line.text == "8 0.5";
        failed |= line.kind == run::OutputLine::Kind::Error;
    }
    return expectedOutput && !failed ? 0 : 1;
}

int main(int argc,
         char* argv[]) {
    if (argc > 1 && std::strcmp(argv[1], "--check-package") == 0) {
        return CheckPortablePackage();
    }
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT | FLAG_VSYNC_HINT |
                   FLAG_WINDOW_HIGHDPI);
    InitWindow(1280, 720, "M++ Editor");
    DEFER(CloseWindow());
#ifndef __APPLE__
    // macOS uses the bundle's ICNS; SetWindowIcon is supported on Windows/Linux.
    const auto iconPath = app_paths::ResourceDir() / "assets" / "icon" / "mpp.png";
    Image icon = LoadImage(iconPath.string().c_str());
    if (icon.data) {
        SetWindowIcon(icon);
        UnloadImage(icon);
    }
#endif
    // raylib quits on Escape by default. The editor uses Escape to close popups
    // (math menu, matrix insert wheel) and cancel deletes, so only the window's
    // close button quits.
    SetExitKey(KEY_NULL);

    Font fonts[FONT_COUNT];
    LoadFontTable(fonts);
    DEFER(UnloadFontTable(fonts));
    Vector2 fontDpi = GetWindowScaleDPI();

    // Allocate Clay's memory arena, deferring deallocation until main terminates
    uint32_t memorySize = Clay_MinMemorySize();
    void* memory = std::malloc(memorySize);
    DEFER(std::free(memory));
    Clay_Arena arena = Clay_CreateArenaWithCapacityAndMemory(memorySize, memory);
    Clay_Initialize(arena,
                    {static_cast<float>(GetScreenWidth()), static_cast<float>(GetScreenHeight())},
                    {HandleClayError, nullptr});
    Clay_SetMeasureTextFunction(ClayRaylibMeasureText, fonts);

    if (argc > 1 && (std::strcmp(argv[1], "--debug") == 0 || std::strcmp(argv[1], "--d") == 0)) {
        Clay_SetDebugModeEnabled(true);
    }

    Editor editor;

    while (!WindowShouldClose()) {

        const Vector2 currentDpi = GetWindowScaleDPI();
        if (currentDpi.x != fontDpi.x || currentDpi.y != fontDpi.y) {
            UnloadFontTable(fonts);
            LoadFontTable(fonts);
            // Cached widths came from the previous font atlas and must be measured again.
            Clay_ResetMeasureTextCache();
            fontDpi = currentDpi;
        }

        Clay_SetLayoutDimensions(
            {static_cast<float>(GetScreenWidth()), static_cast<float>(GetScreenHeight())});
        Vector2 mouse = GetMousePosition();
        Clay_SetPointerState({mouse.x, mouse.y}, IsMouseButtonDown(MOUSE_LEFT_BUTTON));
        Vector2 wheel = GetMouseWheelMoveV();

        // The active file handles its own keyboard and mouse input.
        const bool cursorActivity = HandleActiveFileInput(editor, fonts);

        UpdateLayoutScroll(wheel.x, wheel.y, GetFrameTime(), cursorActivity);

        Clay_BeginLayout();
        Layout(editor);
        Clay_RenderCommandArray commands = Clay_EndLayout(GetFrameTime());

        if (cursorActivity && ScrollEditorCursorIntoView(editor, fonts)) {
            // Apply the new offset before drawing so typing is never rendered
            // off-screen.
            Clay_BeginLayout();
            Layout(editor);
            commands = Clay_EndLayout(GetFrameTime());
        }

        BeginDrawing();
        ClearBackground(BLACK);
        ClayRaylibRender(commands, fonts);

        // Cursor, selection, and anything else the active file draws over Clay
        DrawActiveFileOverlay(editor, fonts);

        EndDrawing();

        // File and tab changes can invalidate text borrowed by this frame's render commands.
        ProcessLayoutActions(editor);
    }
    return 0;
}
