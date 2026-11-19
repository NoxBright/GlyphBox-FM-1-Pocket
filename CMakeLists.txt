cmake_minimum_required(VERSION 3.25)

project(Tracker
    VERSION 0.0.1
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

enable_testing()
add_subdirectory(tests)
