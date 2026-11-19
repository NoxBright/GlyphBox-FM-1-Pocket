# --- Unit tests (doctest) ---------------------------------------------------
add_executable(tracker_unit_tests
    unit/main.cpp
    unit/test_edit.cpp
    unit/test_engine.cpp
    unit/test_framebuffer.cpp
    unit/test_input_log.cpp
    unit/test_instrument_project_screens.cpp
    unit/test_layout.cpp
    unit/test_mix.cpp
    unit/test_model.cpp
    unit/test_pad_grammar.cpp
    unit/test_phrase_screen.cpp
    unit/test_palette.cpp
    unit/test_png.cpp
    unit/test_project_format.cpp
    unit/test_save_load.cpp
    unit/test_sample.cpp
    unit/test_sequencer.cpp
    unit/test_song_chain_screens.cpp
    unit/test_spsc_queue.cpp
    unit/test_starter_kit.cpp
    unit/test_text.cpp
    unit/test_widgets.cpp
    unit/test_window_scale.cpp
    ${PROJECT_SOURCE_DIR}/cmake/realtime_alloc_guard.cpp)
target_link_libraries(tracker_unit_tests PRIVATE tracker_session tracker_engine tracker_ui tracker_platform tracker_doctest)
tracker_set_warnings(tracker_unit_tests)
add_test(NAME unit COMMAND tracker_unit_tests)

# --- Golden screens ---------------------------------------------------------
# Replays input logs headless and compares final frames with reference PNGs in
# tests/golden. To accept intended changes: set TRACKER_UPDATE_GOLDENS=1 and run
# `ctest -R golden`, then review the changed PNGs before committing.
add_executable(tracker_golden_tests
    golden/main.cpp
    golden/test_golden.cpp)
target_link_libraries(tracker_golden_tests PRIVATE tracker_ui tracker_doctest tracker_stb_image)
target_compile_definitions(tracker_golden_tests PRIVATE
    TRACKER_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/golden"
    TRACKER_GOLDEN_OUT="${CMAKE_CURRENT_BINARY_DIR}/golden_out")
tracker_set_warnings(tracker_golden_tests)
add_test(NAME golden COMMAND tracker_golden_tests)

# --- Structural checks -----------------------------------------------------
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    add_test(NAME layer_rule
             COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/check_layers.py ${PROJECT_SOURCE_DIR})
else()
    message(WARNING "Python 3 not found: the layer_rule test is disabled")
endif()

# --- Smoke test --------------------------------------------------------------
# The app must open its window, present a few frames and exit cleanly. SDL's
# dummy video and audio drivers let this run without a desktop or sound card
# (CI). Not "offscreen": on macOS it needs an EGL library that does not exist.
add_test(NAME app_smoke COMMAND tracker --frames 5 --no-vsync)
add_test(NAME app_smoke_layout COMMAND tracker --screen layout --frames 5 --no-vsync)
add_test(NAME app_smoke_song COMMAND tracker --screen song --frames 5 --no-vsync)
# The app must be able to write a screenshot of its first frame.
add_test(NAME app_screenshot
         COMMAND tracker --frames 1 --no-vsync --screenshot ${CMAKE_CURRENT_BINARY_DIR}/app_screenshot.png)
# Replay a recorded input log end to end and save the final frame.
add_test(NAME app_replay
         COMMAND tracker --no-vsync --no-audio --replay ${CMAKE_CURRENT_SOURCE_DIR}/golden/nav_demo.log
                 --final-shot ${CMAKE_CURRENT_BINARY_DIR}/nav_demo_final.png)
# Recording must write a valid log.
add_test(NAME app_record
         COMMAND tracker --no-vsync --frames 10 --record ${CMAKE_CURRENT_BINARY_DIR}/app_record.log)
# The tone must play through a (dummy) audio device without real-time allocations
# (the app exits non-zero if any happen).
add_test(NAME app_tone COMMAND tracker --no-vsync --tone --frames 120)
set_tests_properties(app_smoke app_smoke_layout app_smoke_song app_screenshot app_replay app_record app_tone
                     PROPERTIES ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_AUDIO_DRIVER=dummy")
