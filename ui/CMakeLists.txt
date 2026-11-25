# ui: framebuffer, font, views, input actions.
# May depend on engine and common. Must not depend on SDL, platform or app (DESIGN.md §5.1).
add_library(tracker_ui STATIC
    src/command_text.cpp
    src/font.cpp
    src/fx_text.cpp
    src/sample_kit.cpp
    src/framebuffer.cpp
    src/input/input_log.cpp
    src/name_editor.cpp
    src/input/pad_grammar.cpp
    src/palette.cpp
    src/shell/settings.cpp
    src/png.cpp
    src/screens/chain_screen.cpp
    src/screens/file_screen.cpp
    src/screens/groove_screen.cpp
    src/screens/instrument_screen.cpp
    src/screens/mixer_screen.cpp
    src/screens/phrase_screen.cpp
    src/screens/phrase_functions_screen.cpp
    src/screens/project_screen.cpp
    src/screens/settings_screen.cpp
    src/screens/history_screen.cpp
    src/screens/rack_screen.cpp
    src/screens/sample_screen.cpp
    src/screens/song_screen.cpp
    src/screens/table_screen.cpp
    src/screens/wave_screen.cpp
    src/shell/app_shell.cpp
    src/shell/panels.cpp
    src/test_screen.cpp
    src/text.cpp
    src/widgets.cpp)
target_include_directories(tracker_ui PUBLIC include)
# Generated glyph table (tools/ttf_to_glyphs.py), private to the font code.
target_include_directories(tracker_ui PRIVATE "${PROJECT_SOURCE_DIR}/assets/fonts")
target_link_libraries(tracker_ui
    PUBLIC tracker_engine tracker_common
    PRIVATE tracker_stb_image_write)
tracker_set_warnings(tracker_ui)
