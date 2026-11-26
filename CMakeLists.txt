cmake_minimum_required(VERSION 3.25)

project(GlyphBox
    VERSION 0.5.0
    DESCRIPTION "Controller-driven music tracker"
    LANGUAGES C CXX)

if(PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
    message(FATAL_ERROR "In-source builds are not allowed. Use a preset: cmake --preset <name>")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(TRACKER_WARNINGS_AS_ERRORS "Treat compiler warnings as errors in Tracker's own code" ON)
option(TRACKER_BUILD_TESTS "Build the tests (off for cross builds such as the R36S's)" ON)
option(TRACKER_R36S "Package for the R36S and other RK3326 handhelds (decision 0071)" OFF)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(TrackerWarnings)
include(TrackerDependencies)

# Layers. Dependency direction (DESIGN.md §5.1):
#   app -> platform, ui, engine
#   ui  -> engine
#   engine -> nothing
#   common: plain shared types, header-only; every layer may use it, it uses nothing.
#   platform is the only library that links SDL.
add_subdirectory(common)
add_subdirectory(engine)
add_subdirectory(ui)
add_subdirectory(platform)
add_subdirectory(app)

# Packaging (M5.4): one zip per platform (see app/CMakeLists.txt for what goes in).
set(CPACK_PACKAGE_NAME GlyphBox)
set(CPACK_PACKAGE_VENDOR NoxBright)
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_GENERATOR ZIP)
if(TRACKER_R36S)
    set(CPACK_SYSTEM_NAME R36S) # decision 0071: aarch64 Linux, laid out for the card's ports folder
elseif(APPLE)
    set(CPACK_SYSTEM_NAME macOS)
elseif(WIN32)
    set(CPACK_SYSTEM_NAME Windows)
else()
    set(CPACK_SYSTEM_NAME Linux) # decision 0066: x86-64, which the Steam Deck runs too
endif()
set(CPACK_PACKAGE_FILE_NAME "GlyphBox-${PROJECT_VERSION}-${CPACK_SYSTEM_NAME}")
# The R36S zip unpacks straight into the card's ports folder: GlyphBox.sh and GlyphBox/.
if(TRACKER_R36S)
    set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY OFF)
else()
    set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
endif()
# Windows: the Visual C++ runtime DLLs go beside tracker.exe, so it runs without installing them.
set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
include(InstallRequiredSystemLibraries)
include(CPack)

if(TRACKER_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
