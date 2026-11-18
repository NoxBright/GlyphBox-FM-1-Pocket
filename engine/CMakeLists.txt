# engine: model, sequencer, voices, DSP, export.
# Must not depend on SDL, ui, platform or app (DESIGN.md §5.1).
add_library(tracker_engine STATIC
    src/version.cpp)
target_include_directories(tracker_engine PUBLIC include)
tracker_set_warnings(tracker_engine)
target_compile_definitions(tracker_engine PRIVATE TRACKER_VERSION_STRING="${PROJECT_VERSION}")
