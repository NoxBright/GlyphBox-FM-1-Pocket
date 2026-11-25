cmake_minimum_required(VERSION 3.25)

project(GlyphBox
    VERSION 0.1.0
    DESCRIPTION "LSDJ-inspired controller-driven music tracker"
    LANGUAGES C CXX)

if(PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
    message(FATAL_ERROR "In-source builds are not allowed. Use a preset: cmake --preset <name>")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(TRACKER_WARNINGS_AS_ERRORS "Treat compiler warnings as errors in Tracker's own code" ON)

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
set(CPACK_PACKAGE_NAME Glyph-Box)
set(CPACK_PACKAGE_VENDOR NoxBright)
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_GENERATOR ZIP)
if(APPLE)
    set(CPACK_SYSTEM_NAME macOS)
elseif(WIN32)
    set(CPACK_SYSTEM_NAME Windows)
else()
    set(CPACK_SYSTEM_NAME Linux) # decision 0066: x86-64, which the Steam Deck runs too
endif()
set(CPACK_PACKAGE_FILE_NAME "Glyph-Box-${PROJECT_VERSION}-${CPACK_SYSTEM_NAME}")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
# Windows: the Visual C++ runtime DLLs go beside tracker.exe, so it runs without installing them.
set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
include(InstallRequiredSystemLibraries)
include(CPack)

enable_testing()
add_subdirectory(tests)
