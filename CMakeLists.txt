cmake_minimum_required(VERSION 3.20)
if(POLICY CMP0177)
  cmake_policy(SET CMP0177 NEW)
endif()
project(mplusplus LANGUAGES C CXX)

option(MPLUSPLUS_PORTABLE "Build release packages with static editor dependencies" OFF)
set(MPP_RELEASE_VERSION "0.0.0" CACHE STRING "Release bundle version")
set(MPP_RELEASE_BUILD "1" CACHE STRING "Release bundle build number")
if(MPLUSPLUS_PORTABLE)
  set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(GLFW_BUILD_WAYLAND ON CACHE BOOL "Build Wayland support for Linux releases")
    set(GLFW_BUILD_X11 ON CACHE BOOL "Build X11 support for Linux releases")
    set(NFD_PORTAL ON CACHE BOOL "Use desktop portal file dialogs for Linux releases")
  endif()
endif()

# Clay's CLAY({...}) macros rely on designated initializers, which need C++20.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

# --- Dependencies -----------------------------------------------------------

include(FetchContent)

set(RAYLIB_VERSION 5.5)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
set(CUSTOMIZE_BUILD OFF CACHE BOOL "" FORCE)

# Use a system raylib if one matching the version is installed, otherwise
# download and build it from source.
if(NOT MPLUSPLUS_PORTABLE)
  find_package(raylib ${RAYLIB_VERSION} QUIET)
endif()
if(MPLUSPLUS_PORTABLE OR NOT raylib_FOUND)
  FetchContent_Declare(
    raylib
    URL https://github.com/raysan5/raylib/archive/refs/tags/${RAYLIB_VERSION}.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  )
  FetchContent_MakeAvailable(raylib)
endif()

FetchContent_Declare(
  nativefiledialog
  URL https://github.com/btzy/nativefiledialog-extended/archive/refs/tags/v1.2.1.tar.gz
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(nativefiledialog)

# Libraries for programs written in M++ (not linked into the editor). Running
# a document compiles it against runtime/include, Eigen and Boost.Math; all
# three are header-only and copied to <build>/runtime/include below.
# SOURCE_SUBDIR points at a folder without a CMakeLists.txt so only the
# sources are downloaded, without configuring their own builds and tests.
FetchContent_Declare(
  eigen
  URL https://gitlab.com/libeigen/eigen/-/archive/3.4.0/eigen-3.4.0.tar.gz
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  SOURCE_SUBDIR do-not-configure
)
FetchContent_Declare(
  boost_math
  URL https://github.com/boostorg/math/archive/refs/tags/boost-1.86.0.tar.gz
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  SOURCE_SUBDIR do-not-configure
)
FetchContent_MakeAvailable(eigen boost_math)

# Clay is a single-header library vendored in src/lib.
add_library(clay INTERFACE)
target_include_directories(clay SYSTEM INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src/lib)

# --- Warnings ---------------------------------------------------------------

function(mplusplus_set_warnings target)
  if(MSVC)
    # /Zc:preprocessor gives MSVC a standard-conforming preprocessor, which
    # clay's variadic macros need.
    target_compile_options(${target} PRIVATE /W4 /Zc:preprocessor /utf-8)
  else()
    # Clay layouts deliberately leave most config fields default-initialized.
    target_compile_options(${target} PRIVATE -Wall -Wextra
      -Wno-missing-field-initializers)
  endif()
endfunction()

# --- Core library -----------------------------------------------------------
# The parser, math nodes, and file types (including how each file type renders
# and handles input). Both the app and the tests link against this. It links
# raylib, but tests never open a window as long as they don't call raylib.

add_library(mplusplus_core STATIC
  src/platform/AppPaths.cpp
  src/editor/editor.cpp
  src/editor/fileBase.cpp
  src/editor/fileText.cpp
  src/editor/fileTextView.cpp
  src/editor/TextBuffer.cpp
  src/editor/GraphTab.cpp
  src/editor/fileMpp.cpp
  src/editor/fileMppView.cpp
  src/editor/fileMppEdit.cpp
  src/editor/fileMppSelection.cpp
  src/editor/fileMppHistory.cpp
  src/math/BigOpNode.cpp
  src/math/DelimNode.cpp
  src/math/ExpoNode.cpp
  src/math/FracNode.cpp
  src/math/GraphNode.cpp
  src/math/GraphSettings.cpp
  src/math/GreekNode.cpp
  src/math/LineNode.cpp
  src/math/MatrixNode.cpp
  src/math/NodeStyle.cpp
  src/math/Options.cpp
  src/math/SqrtNode.cpp
  src/math/SubNode.cpp
  src/math/SymbolNode.cpp
  src/math/TableNode.cpp
  src/math/TextNode.cpp
  src/lang/Ast.cpp
  src/lang/Builtins.cpp
  src/lang/Checker.cpp
  src/lang/CodeGen.cpp
  src/lang/Compile.cpp
  src/lang/Highlight.cpp
  src/lang/Lower.cpp
  src/lang/Parser.cpp
  src/parser/parser.cpp
  src/run/Run.cpp
  src/run/Process.cpp
  src/run/Results.cpp
  src/run/Toolchain.cpp
  src/run/Driver.cpp
  src/ui/clay_impl.cpp
  src/ui/clay_renderer_raylib.cpp
  src/ui/TextInput.cpp
)
target_include_directories(mplusplus_core PUBLIC src)
target_link_libraries(mplusplus_core PUBLIC raylib clay)

# --- Runtime for M++ programs ------------------------------------------------
# The headers a compiled M++ program includes, gathered in one folder next to
# the executable: <build>/runtime/include/{mpp,Eigen,boost}. The editor finds
# it there (or through MPP_RUNTIME_INCLUDE_DIR, set for tests and dev builds).
set(MPP_RUNTIME_INCLUDE_DIR ${CMAKE_BINARY_DIR}/runtime/include)
# Third-party headers only change with the pinned versions above: copy once.
file(COPY ${eigen_SOURCE_DIR}/Eigen DESTINATION ${MPP_RUNTIME_INCLUDE_DIR})
file(COPY ${boost_math_SOURCE_DIR}/include/boost DESTINATION ${MPP_RUNTIME_INCLUDE_DIR})
# Our own runtime changes during development. Keep timestamps of unchanged
# headers: Clang validates them when loading the runtime's precompiled header.
file(GLOB MPP_RUNTIME_HEADERS CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/runtime/include/mpp/*.hpp)
# macOS creates AppleDouble metadata files on shared/non-native filesystems.
list(FILTER MPP_RUNTIME_HEADERS EXCLUDE REGEX "/\\._[^/]*$")
add_custom_target(mplusplus_copy_runtime
  COMMAND ${CMAKE_COMMAND} -E make_directory ${MPP_RUNTIME_INCLUDE_DIR}/mpp
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
    ${MPP_RUNTIME_HEADERS} ${MPP_RUNTIME_INCLUDE_DIR}/mpp
  VERBATIM)
add_dependencies(mplusplus_core mplusplus_copy_runtime)
if(NOT MPLUSPLUS_PORTABLE)
  target_compile_definitions(mplusplus_core PUBLIC
    MPP_RUNTIME_INCLUDE_DIR="${MPP_RUNTIME_INCLUDE_DIR}")
endif()
mplusplus_set_warnings(mplusplus_core)

# --- Executable -------------------------------------------------------------

add_executable(mplusplus
  src/main.cpp
  src/ui/font.cpp
  src/ui/file_dialog.cpp
  src/ui/layout.cpp
)
target_link_libraries(mplusplus PRIVATE mplusplus_core nfd)
mplusplus_set_warnings(mplusplus)

if(WIN32)
  enable_language(RC)
  file(TO_CMAKE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/packaging/icons/mpp.ico" MPP_ICON_FILE)
  configure_file(packaging/windows/icon.rc.in "${CMAKE_CURRENT_BINARY_DIR}/icon.rc" @ONLY)
  target_sources(mplusplus PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/icon.rc")
  set_property(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/icon.rc" PROPERTY OBJECT_DEPENDS "${MPP_ICON_FILE}")
endif()

if(MSVC)
  set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT mplusplus)
endif()

if(APPLE)
  target_link_libraries(mplusplus PRIVATE
    "-framework IOKit" "-framework Cocoa" "-framework OpenGL")
endif()

if(MPLUSPLUS_PORTABLE AND WIN32 AND NOT MSVC)
  target_link_options(mplusplus PRIVATE -static -static-libgcc -static-libstdc++)
endif()

if(MPLUSPLUS_PORTABLE AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND
   CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_link_options(mplusplus PRIVATE -static-libgcc -static-libstdc++)
endif()

if(MPLUSPLUS_PORTABLE AND APPLE)
  set(MPP_MAC_ICON "${CMAKE_CURRENT_SOURCE_DIR}/packaging/icons/mpp.icns")
  target_sources(mplusplus PRIVATE "${MPP_MAC_ICON}")
  set_source_files_properties("${MPP_MAC_ICON}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set_target_properties(mplusplus PROPERTIES
    MACOSX_BUNDLE TRUE
    OUTPUT_NAME "M++"
    MACOSX_BUNDLE_ICON_FILE "mpp.icns"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Info.plist.in")
  set(MPP_INSTALL_RESOURCES "M++.app/Contents/Resources")
else()
  set(MPP_INSTALL_RESOURCES ".")
endif()

install(TARGETS mplusplus
  BUNDLE DESTINATION . COMPONENT Runtime
  RUNTIME DESTINATION . COMPONENT Runtime)
install(DIRECTORY assets DESTINATION "${MPP_INSTALL_RESOURCES}" COMPONENT Runtime)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  install(FILES packaging/linux/README.txt DESTINATION . COMPONENT Runtime)
endif()
install(DIRECTORY "${MPP_RUNTIME_INCLUDE_DIR}/" DESTINATION "${MPP_INSTALL_RESOURCES}/runtime/include"
  COMPONENT Runtime)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/packaging/licenses/"
  DESTINATION "${MPP_INSTALL_RESOURCES}/licenses" COMPONENT Runtime)
install(FILES "${raylib_SOURCE_DIR}/LICENSE" DESTINATION "${MPP_INSTALL_RESOURCES}/licenses"
  RENAME raylib.txt COMPONENT Runtime OPTIONAL)
install(FILES "${nativefiledialog_SOURCE_DIR}/LICENSE" DESTINATION "${MPP_INSTALL_RESOURCES}/licenses"
  RENAME nativefiledialog.txt COMPONENT Runtime)
install(FILES "${eigen_SOURCE_DIR}/COPYING.MPL2" DESTINATION "${MPP_INSTALL_RESOURCES}/licenses"
  RENAME Eigen-MPL2.txt COMPONENT Runtime)
install(FILES "${boost_math_SOURCE_DIR}/LICENSE" DESTINATION "${MPP_INSTALL_RESOURCES}/licenses"
  RENAME Boost.txt COMPONENT Runtime)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/src/lib/clay.h" DESTINATION "${MPP_INSTALL_RESOURCES}/licenses"
  RENAME clay.h COMPONENT Runtime)

# Copy assets next to the binary on every build; POST_BUILD alone misses
# asset-only changes when the executable itself is already up to date.
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets)
  if(MPLUSPLUS_PORTABLE AND APPLE)
    set(MPP_BUILD_RESOURCES "$<TARGET_BUNDLE_CONTENT_DIR:mplusplus>/Resources")
  else()
    set(MPP_BUILD_RESOURCES "$<TARGET_FILE_DIR:mplusplus>")
  endif()
  add_custom_target(mplusplus_copy_assets
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      ${CMAKE_CURRENT_SOURCE_DIR}/assets "${MPP_BUILD_RESOURCES}/assets")
  add_dependencies(mplusplus mplusplus_copy_assets)
endif()

# --- Tests ------------------------------------------------------------------
# Run with: ctest --test-dir build --output-on-failure   (or ./test.sh)

option(MPLUSPLUS_BUILD_TESTS "Build the M++ unit tests" ON)

if(MPLUSPLUS_BUILD_TESTS)
  enable_testing()

  # Use a system GoogleTest if installed, otherwise download it.
  find_package(GTest QUIET)
  if(NOT GTest_FOUND)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_Declare(
      googletest
      URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(googletest)
  endif()

  # New test files: drop a *_test.cpp file into tests/ and re-run CMake.
  file(GLOB MPLUSPLUS_TEST_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/*_test.cpp)
  list(FILTER MPLUSPLUS_TEST_SOURCES EXCLUDE REGEX "/\\._[^/]*$")

  add_executable(mplusplus_tests ${MPLUSPLUS_TEST_SOURCES})
  target_include_directories(mplusplus_tests PRIVATE tests)
  target_compile_definitions(mplusplus_tests PRIVATE MPP_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(mplusplus_tests PRIVATE mplusplus_core GTest::gtest_main)
  mplusplus_set_warnings(mplusplus_tests)

  include(GoogleTest)
  gtest_discover_tests(mplusplus_tests)
endif()
