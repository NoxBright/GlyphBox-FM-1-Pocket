# --- Unit tests (doctest) ---------------------------------------------------
add_executable(tracker_unit_tests
    unit/main.cpp
    unit/test_autosave.cpp
    unit/test_ceph.cpp
    unit/test_chip.cpp
    unit/test_commands.cpp
    unit/test_data_folder.cpp
    unit/test_demos.cpp
    unit/test_edit.cpp
    unit/test_effects.cpp
    unit/test_engine.cpp
    unit/test_audition.cpp
    unit/test_bounce.cpp
    unit/test_duck.cpp
    unit/test_effects_0067.cpp
    unit/test_voice.cpp
    unit/test_shark.cpp
    unit/test_export.cpp
    unit/test_folders.cpp
    unit/test_framebuffer.cpp
    unit/test_input_log.cpp
    unit/test_instrument_project_screens.cpp
    unit/test_name_entry.cpp
    unit/test_layout.cpp
    unit/test_live.cpp
    unit/test_manual.cpp
    unit/test_midi_clock.cpp
    unit/test_midi_out.cpp
    unit/test_mix.cpp
    unit/test_mixer.cpp
    unit/test_model.cpp
    unit/test_pad_grammar.cpp
    unit/test_phrase_screen.cpp
    unit/test_palette.cpp
    unit/test_png.cpp
    unit/test_project_format.cpp
    unit/test_rack.cpp
    unit/test_rack_screen.cpp
    unit/test_render.cpp
    unit/test_save_load.cpp
    unit/test_resampler.cpp
    unit/test_sample.cpp
    unit/test_selection.cpp
    unit/test_settings.cpp
    unit/test_sequencer.cpp
    unit/test_song_chain_screens.cpp
    unit/test_spsc_queue.cpp
    unit/test_starter_kit.cpp
    unit/test_text.cpp
    unit/test_undo.cpp
    unit/test_waves.cpp
    unit/test_widgets.cpp
    unit/test_window_scale.cpp
    ${PROJECT_SOURCE_DIR}/cmake/realtime_alloc_guard.cpp)
target_link_libraries(tracker_unit_tests PRIVATE tracker_appcore tracker_session tracker_engine tracker_ui tracker_platform tracker_doctest)
tracker_set_warnings(tracker_unit_tests)
target_compile_definitions(tracker_unit_tests PRIVATE TRACKER_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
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

# --- Golden audio -------------------------------------------------------------
# The fixture song is written as a project file, rendered by the real
# glyphbox-render CLI, and compared with tests/audio/demo.wav (PLAN.md 5.3).
# To accept an intended change: set TRACKER_UPDATE_GOLDENS=1, run
# `ctest -R golden_audio`, listen to the new WAV, then commit it.
add_executable(tracker_golden_audio audio/golden_audio.cpp)
target_link_libraries(tracker_golden_audio PRIVATE tracker_engine tracker_platform)
tracker_set_warnings(tracker_golden_audio)
set(TRACKER_AUDIO_OUT ${CMAKE_CURRENT_BINARY_DIR}/golden_audio_out)
add_test(NAME golden_audio_fixture
         COMMAND tracker_golden_audio --write-demo ${TRACKER_AUDIO_OUT}/demo.trk)
add_test(NAME golden_audio_render
         COMMAND tracker_render ${TRACKER_AUDIO_OUT}/demo.trk ${TRACKER_AUDIO_OUT}/demo.wav --seconds 4)
add_test(NAME golden_audio
         COMMAND tracker_golden_audio --compare ${CMAKE_CURRENT_SOURCE_DIR}/audio/demo.wav ${TRACKER_AUDIO_OUT}/demo.wav)
set_tests_properties(golden_audio_fixture PROPERTIES FIXTURES_SETUP demo_trk)
set_tests_properties(golden_audio_render PROPERTIES FIXTURES_REQUIRED demo_trk FIXTURES_SETUP demo_wav)
set_tests_properties(golden_audio PROPERTIES FIXTURES_REQUIRED demo_wav)
# The M2 fixture: arpeggio, slides, glide, retrigger, chance, vibrato, a table and a swing groove.
add_test(NAME golden_audio_m2_fixture COMMAND tracker_golden_audio --write-m2-demo ${TRACKER_AUDIO_OUT}/m2_demo.trk)
add_test(NAME golden_audio_m2_render
         COMMAND tracker_render ${TRACKER_AUDIO_OUT}/m2_demo.trk ${TRACKER_AUDIO_OUT}/m2_demo.wav --seconds 4)
add_test(NAME golden_audio_m2
         COMMAND tracker_golden_audio --compare ${CMAKE_CURRENT_SOURCE_DIR}/audio/m2_demo.wav ${TRACKER_AUDIO_OUT}/m2_demo.wav)
set_tests_properties(golden_audio_m2_fixture PROPERTIES FIXTURES_SETUP m2_trk)
set_tests_properties(golden_audio_m2_render PROPERTIES FIXTURES_REQUIRED m2_trk FIXTURES_SETUP m2_wav)
set_tests_properties(golden_audio_m2 PROPERTIES FIXTURES_REQUIRED m2_wav)
# The M3.1 fixture: Pulse, Wave and Noise instruments with envelopes, sweep and crush.
add_test(NAME golden_audio_chip_fixture COMMAND tracker_golden_audio --write-chip-demo ${TRACKER_AUDIO_OUT}/chip_demo.trk)
add_test(NAME golden_audio_chip_render
         COMMAND tracker_render ${TRACKER_AUDIO_OUT}/chip_demo.trk ${TRACKER_AUDIO_OUT}/chip_demo.wav --seconds 3)
add_test(NAME golden_audio_chip
         COMMAND tracker_golden_audio --compare ${CMAKE_CURRENT_SOURCE_DIR}/audio/chip_demo.wav ${TRACKER_AUDIO_OUT}/chip_demo.wav)
set_tests_properties(golden_audio_chip_fixture PROPERTIES FIXTURES_SETUP chip_trk)
set_tests_properties(golden_audio_chip_render PROPERTIES FIXTURES_REQUIRED chip_trk FIXTURES_SETUP chip_wav)
set_tests_properties(golden_audio_chip PROPERTIES FIXTURES_REQUIRED chip_wav)
# The CEPH fixture (decision 0052): one track per model, two with MOD.
add_test(NAME golden_audio_ceph_fixture COMMAND tracker_golden_audio --write-ceph-demo ${TRACKER_AUDIO_OUT}/ceph_demo.trk)
add_test(NAME golden_audio_ceph_render
         COMMAND tracker_render ${TRACKER_AUDIO_OUT}/ceph_demo.trk ${TRACKER_AUDIO_OUT}/ceph_demo.wav --seconds 3)
add_test(NAME golden_audio_ceph
         COMMAND tracker_golden_audio --compare ${CMAKE_CURRENT_SOURCE_DIR}/audio/ceph_demo.wav ${TRACKER_AUDIO_OUT}/ceph_demo.wav)
set_tests_properties(golden_audio_ceph_fixture PROPERTIES FIXTURES_SETUP ceph_trk)
set_tests_properties(golden_audio_ceph_render PROPERTIES FIXTURES_REQUIRED ceph_trk FIXTURES_SETUP ceph_wav)
set_tests_properties(golden_audio_ceph PROPERTIES FIXTURES_REQUIRED ceph_wav)
# The M3.3 fixture: every v1 effect on the chip song, the bass filter swept by the FX column.
add_test(NAME golden_audio_rack_fixture COMMAND tracker_golden_audio --write-rack-demo ${TRACKER_AUDIO_OUT}/rack_demo.trk)
add_test(NAME golden_audio_rack_render
         COMMAND tracker_render ${TRACKER_AUDIO_OUT}/rack_demo.trk ${TRACKER_AUDIO_OUT}/rack_demo.wav --seconds 3)
add_test(NAME golden_audio_rack
         COMMAND tracker_golden_audio --compare ${CMAKE_CURRENT_SOURCE_DIR}/audio/rack_demo.wav ${TRACKER_AUDIO_OUT}/rack_demo.wav)
set_tests_properties(golden_audio_rack_fixture PROPERTIES FIXTURES_SETUP rack_trk)
set_tests_properties(golden_audio_rack_render PROPERTIES FIXTURES_REQUIRED rack_trk FIXTURES_SETUP rack_wav)
set_tests_properties(golden_audio_rack PROPERTIES FIXTURES_REQUIRED rack_wav)
# The M3 exit fixture: chip and sample tracks, effects on all, sends and master, FX automation.
add_test(NAME golden_audio_mix_fixture COMMAND tracker_golden_audio --write-mix-demo ${TRACKER_AUDIO_OUT}/mix_demo.trk)
add_test(NAME golden_audio_mix_render
         COMMAND tracker_render ${TRACKER_AUDIO_OUT}/mix_demo.trk ${TRACKER_AUDIO_OUT}/mix_demo.wav --seconds 4)
# Every processor at once (reverb, limiter, EQ, compressors): rounding differences between
# compilers' maths libraries reach a few LSB, so this one allows 16 LSB (about -66 dB) per
# sample; the RMS difference must still stay under 4 LSB. Bit-exact on one platform.
add_test(NAME golden_audio_mix
         COMMAND tracker_golden_audio --compare ${CMAKE_CURRENT_SOURCE_DIR}/audio/mix_demo.wav ${TRACKER_AUDIO_OUT}/mix_demo.wav 16)
set_tests_properties(golden_audio_mix_fixture PROPERTIES FIXTURES_SETUP mix_trk)
set_tests_properties(golden_audio_mix_render PROPERTIES FIXTURES_REQUIRED mix_trk FIXTURES_SETUP mix_wav)
set_tests_properties(golden_audio_mix PROPERTIES FIXTURES_REQUIRED mix_wav)
# The M3 zipper listening test: a resonant filter swept by the FX column, step by step.
add_test(NAME golden_audio_sweep_fixture COMMAND tracker_golden_audio --write-sweep-demo ${TRACKER_AUDIO_OUT}/filter_sweep.trk)
add_test(NAME golden_audio_sweep_render
         COMMAND tracker_render ${TRACKER_AUDIO_OUT}/filter_sweep.trk ${TRACKER_AUDIO_OUT}/filter_sweep.wav --seconds 8)
add_test(NAME golden_audio_sweep
         COMMAND tracker_golden_audio --compare ${CMAKE_CURRENT_SOURCE_DIR}/audio/filter_sweep.wav ${TRACKER_AUDIO_OUT}/filter_sweep.wav)
set_tests_properties(golden_audio_sweep_fixture PROPERTIES FIXTURES_SETUP sweep_trk)
set_tests_properties(golden_audio_sweep_render PROPERTIES FIXTURES_REQUIRED sweep_trk FIXTURES_SETUP sweep_wav)
set_tests_properties(golden_audio_sweep PROPERTIES FIXTURES_REQUIRED sweep_wav)
# glyphbox-render reads imported samples from the project's samples/ folder (M2.7).
add_test(NAME render_samples_fixture
         COMMAND tracker_golden_audio --write-sample-project ${TRACKER_AUDIO_OUT}/sample_project)
add_test(NAME render_samples
         COMMAND tracker_render ${TRACKER_AUDIO_OUT}/sample_project/project.trk ${TRACKER_AUDIO_OUT}/sample_project.wav
                 --seconds 0.5)
add_test(NAME render_samples_sound
         COMMAND tracker_golden_audio --expect-sound ${TRACKER_AUDIO_OUT}/sample_project.wav)
set_tests_properties(render_samples_fixture PROPERTIES FIXTURES_SETUP sample_trk)
set_tests_properties(render_samples PROPERTIES FIXTURES_REQUIRED sample_trk FIXTURES_SETUP sample_wav)
set_tests_properties(render_samples_sound PROPERTIES FIXTURES_REQUIRED sample_wav)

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
                 --final-shot ${CMAKE_CURRENT_BINARY_DIR}/nav_demo_final.png
                 --projects ${CMAKE_CURRENT_BINARY_DIR}/replay_projects)
# Recording must write a valid log.
add_test(NAME app_record
         COMMAND tracker --no-vsync --frames 10 --record ${CMAKE_CURRENT_BINARY_DIR}/app_record.log
                 --projects ${CMAKE_CURRENT_BINARY_DIR}/replay_projects)
# Tests that replay input use projects folders in the build tree: unsaved work
# left at exit is kept for recovery (M4.5) and must never reach the user's own.
# The tone must play through a (dummy) audio device without real-time allocations
# (the app exits non-zero if any happen).
add_test(NAME app_tone COMMAND tracker --no-vsync --tone --frames 120)
# Save a project with controller input only (a replayed log), then render the
# saved file headless: the app's save path and glyphbox-render agree (M1 exit).
# A save from an earlier run must not stand in for this one: the slot starts empty.
add_test(NAME app_save_clean COMMAND ${CMAKE_COMMAND} -E rm -rf ${CMAKE_CURRENT_BINARY_DIR}/app_projects)
set_tests_properties(app_save_clean PROPERTIES FIXTURES_SETUP app_save_empty)
add_test(NAME app_save
         COMMAND tracker --no-vsync --no-audio --replay ${CMAKE_CURRENT_SOURCE_DIR}/golden/app_save.log
                 --projects ${CMAKE_CURRENT_BINARY_DIR}/app_projects)
set_tests_properties(app_save PROPERTIES FIXTURES_REQUIRED app_save_empty)
add_test(NAME app_save_render
         COMMAND tracker_render ${CMAKE_CURRENT_BINARY_DIR}/app_projects/slot-00/project.trk
                 ${CMAKE_CURRENT_BINARY_DIR}/app_projects/slot-00.wav --seconds 1)
set_tests_properties(app_save PROPERTIES FIXTURES_SETUP app_saved)
set_tests_properties(app_save_render PROPERTIES FIXTURES_REQUIRED app_saved)
set_tests_properties(app_smoke app_smoke_layout app_smoke_song app_screenshot app_replay app_record app_tone app_save
                     PROPERTIES ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_AUDIO_DRIVER=dummy")

# Engine benchmark (PLAN.md §5.3, M3 exit criterion): the stress song must use under
# 25 % of each 256-frame block at 48 kHz on average. Enforced in optimised builds;
# Debug only reports. Run `tracker_bench --seconds 60` for a longer measurement.
add_executable(tracker_bench bench/bench_main.cpp ${PROJECT_SOURCE_DIR}/cmake/realtime_alloc_guard.cpp)
target_link_libraries(tracker_bench PRIVATE tracker_engine)
tracker_set_warnings(tracker_bench)
add_test(NAME benchmark COMMAND tracker_bench --seconds 10)


# --- Export (M4.1) and the M4 exit criterion ----------------------------------
# glyphbox-render exports the M3 demo: the song once plus its tail, mix and stems.
add_test(NAME export_render
         COMMAND tracker_render ${TRACKER_AUDIO_OUT}/mix_demo.trk --export ${CMAKE_CURRENT_BINARY_DIR}/export_render)
set_tests_properties(export_render PROPERTIES FIXTURES_REQUIRED mix_trk)
# The app opens the demo from a slot, plays it while capturing one second of its
# live output (through a real or dummy audio device), then exports it from the
# Project screen. The capture must equal the start of the export, bit for bit.
set(TRACKER_CAPTURE_DIR ${CMAKE_CURRENT_BINARY_DIR}/capture_projects)
# An export from an earlier run must not stand in for this one's: start from nothing.
add_test(NAME export_capture_clean COMMAND ${CMAKE_COMMAND} -E rm -rf ${TRACKER_CAPTURE_DIR})
set_tests_properties(export_capture_clean PROPERTIES FIXTURES_SETUP capture_empty)
add_test(NAME export_capture_fixture
         COMMAND tracker_golden_audio --write-mix-demo ${TRACKER_CAPTURE_DIR}/slot-00/project.trk)
set_tests_properties(export_capture_fixture PROPERTIES FIXTURES_REQUIRED capture_empty)
add_test(NAME export_capture_app
         COMMAND tracker --no-vsync --realtime --projects ${TRACKER_CAPTURE_DIR} --open-slot 0
                 --replay ${CMAKE_CURRENT_SOURCE_DIR}/golden/play_export.log
                 --capture ${CMAKE_CURRENT_BINARY_DIR}/capture.wav 1)
add_test(NAME export_capture
         COMMAND tracker_golden_audio --compare-capture ${CMAKE_CURRENT_BINARY_DIR}/capture.wav
                 ${TRACKER_CAPTURE_DIR}/exports/slot-00/mix.wav)
set_tests_properties(export_capture_fixture PROPERTIES FIXTURES_SETUP capture_trk)
# SDL's dummy audio driver: a real-time device thread with no hardware, so the test runs the
# same on any machine (it passed on a real device too when it was written, decision 0033).
set_tests_properties(export_capture_app PROPERTIES FIXTURES_REQUIRED capture_trk FIXTURES_SETUP capture_wav
                     ENVIRONMENT "SDL_AUDIO_DRIVER=dummy")
set_tests_properties(export_capture PROPERTIES FIXTURES_REQUIRED capture_wav)

# --- MIDI clock (M4.2) ---------------------------------------------------------
# Listing ports and asking for ports that may not exist must never fail the app:
# missing MIDI is reported and the app runs on (CI machines have no MIDI ports).
add_test(NAME app_midi_list COMMAND tracker --list-midi)
add_test(NAME app_midi_ports COMMAND tracker --no-vsync --frames 10 --midi-out 0 --midi-in 0)
set_tests_properties(app_midi_ports PROPERTIES ENVIRONMENT "SDL_AUDIO_DRIVER=dummy")

# --- Autosave and crash recovery (M4.5) ------------------------------------------
# The M4 exit criterion: killing the app mid-edit loses at most the last autosave
# interval. Run 1 edits the tempo (128 -> 148, autosaved), edits it again (158)
# less than an interval before it ends abruptly (no clean-up, like a kill). Run 2
# finds the unsaved work and recovers it: 148, only the last few seconds lost.
set(TRACKER_AUTOSAVE_DIR ${CMAKE_CURRENT_BINARY_DIR}/autosave_projects)
add_test(NAME autosave_clean COMMAND ${CMAKE_COMMAND} -E rm -rf ${TRACKER_AUTOSAVE_DIR})
add_test(NAME autosave_crash
         COMMAND tracker --no-vsync --no-audio --projects ${TRACKER_AUTOSAVE_DIR}
                 --replay ${CMAKE_CURRENT_SOURCE_DIR}/golden/autosave_crash.log --crash-at-frame 700)
add_test(NAME autosave_recover
         COMMAND tracker --no-vsync --no-audio --projects ${TRACKER_AUTOSAVE_DIR} --recover --frames 2)
set_tests_properties(autosave_clean PROPERTIES FIXTURES_SETUP autosave_dir)
set_tests_properties(autosave_crash PROPERTIES FIXTURES_REQUIRED autosave_dir FIXTURES_SETUP autosave_left
                     PASS_REGULAR_EXPRESSION "crashing on purpose at frame 700")
set_tests_properties(autosave_recover PROPERTIES FIXTURES_REQUIRED autosave_left
                     PASS_REGULAR_EXPRESSION "recover: RECOVERED: SAVE IT TO KEEP IT, tempo 148")

# --- Settings (M4.6) ------------------------------------------------------------------
# Every app test reads (and, if a test changed a setting, would write) a settings file in
# the build tree, never the user's own: the user's audio device, scale or fullscreen
# choice must not change how a test runs.
set(TRACKER_TEST_SETTINGS "TRACKER_SETTINGS=${CMAKE_CURRENT_BINARY_DIR}/test_settings.txt")
foreach(t app_smoke app_smoke_layout app_smoke_song app_screenshot app_replay app_record app_tone app_save
          export_capture_app app_midi_list app_midi_ports autosave_crash autosave_recover)
    set_property(TEST ${t} APPEND PROPERTY ENVIRONMENT ${TRACKER_TEST_SETTINGS})
endforeach()
# These open the window too: SDL's dummy video driver, so they run where there is no display
# (Linux CI has none; decision 0066), as the smoke tests above already do.
foreach(t export_capture_app app_midi_ports autosave_crash autosave_recover)
    set_property(TEST ${t} APPEND PROPERTY ENVIRONMENT "SDL_VIDEO_DRIVER=dummy")
endforeach()

# --- GlyphBox Pocket (fm1/core: the FM-1's engine, in C) against the desktop engine ----------------------
add_library(glyphbox_pocket STATIC
    ${PROJECT_SOURCE_DIR}/fm1/core/pk_song.c
    ${PROJECT_SOURCE_DIR}/fm1/core/pk_seq.c
    ${PROJECT_SOURCE_DIR}/fm1/core/pk_voice.c
    ${PROJECT_SOURCE_DIR}/fm1/core/pk_engine.c
    ${PROJECT_SOURCE_DIR}/fm1/core/pk_file.c
    ${PROJECT_SOURCE_DIR}/fm1/ui/pk_ui.c)
set_target_properties(glyphbox_pocket PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
if(MSVC)
    target_compile_options(glyphbox_pocket PRIVATE /W4 /WX /utf-8)
else()
    target_compile_options(glyphbox_pocket PRIVATE -Wall -Wextra -Werror -Wshadow)
endif()
add_executable(fm1_pocket_tests unit/main.cpp fm1/test_pocket.cpp fm1/test_pocket_ui.cpp fm1/test_pocket_file.cpp)
target_link_libraries(fm1_pocket_tests PRIVATE glyphbox_pocket tracker_engine tracker_doctest tracker_stb_image
    tracker_stb_image_write)
target_compile_definitions(fm1_pocket_tests PRIVATE
    TRACKER_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/golden"
    TRACKER_GOLDEN_OUT="${CMAKE_CURRENT_BINARY_DIR}/golden_out")
tracker_set_warnings(fm1_pocket_tests)
add_test(NAME fm1_pocket COMMAND fm1_pocket_tests)
