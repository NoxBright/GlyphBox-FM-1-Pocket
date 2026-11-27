# engine: model, sequencer, voices, DSP, export.
# May depend on common. Must not depend on SDL, ui, platform or app (DESIGN.md §5.1).
add_library(tracker_engine STATIC
    src/document.cpp
    src/io/project_format.cpp
    src/io/wav_writer.cpp
    src/render/offline.cpp
    src/engine.cpp
    src/model/edit.cpp
    src/model/queries.cpp
    src/sample/sample_data.cpp
    src/sample/sample_library.cpp
    src/sample/sample_params.cpp
    src/sample/sample_voice.cpp
    src/sample/sinc_tables.cpp
    src/sample/starter_kit.cpp
    src/rack/bus_effects.cpp
    src/rack/drive.cpp
    src/rack/effect_info.cpp
    src/rack/effects.cpp
    src/rack/rack_host.cpp
    src/sequencer.cpp
    src/synth/ceph_params.cpp
    src/synth/ceph_voice.cpp
    src/synth/chip_params.cpp
    src/synth/chip_voice.cpp
    src/synth/voice_shaper.cpp
    src/synth/shark_params.cpp
    src/synth/shark_voice.cpp
    src/synth/drawn_waves.cpp
    src/synth/wave_tables.cpp
    src/version.cpp)
target_include_directories(tracker_engine PUBLIC include)
target_link_libraries(tracker_engine
    PUBLIC tracker_common
    PRIVATE tracker_dr_wav)
tracker_set_warnings(tracker_engine)
target_compile_definitions(tracker_engine PRIVATE TRACKER_VERSION_STRING="${PROJECT_VERSION}")
