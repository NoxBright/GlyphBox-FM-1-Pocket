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
    src/screens/voice_screen.cpp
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

# A second, local-only font for the FONT setting (decision 0068). District Digital by DamienG
# (ZX Origins) may be used in an app but not redistributed, so it never enters the repository:
# when its folder sits in the source tree (or TRACKER_LOCAL_FONT names its .h), the table is
# generated into the build tree and compiled in; otherwise FONT offers Torrent alone.
set(TRACKER_LOCAL_FONT "${PROJECT_SOURCE_DIR}/District Digital/Source/District Digital.h"
    CACHE FILEPATH "A ZX Origins font header for the FONT setting (local builds only)")
set(TRACKER_LOCAL_FONT_NAME "DISTRICT" CACHE STRING "The FONT setting's name for TRACKER_LOCAL_FONT")
if(EXISTS "${TRACKER_LOCAL_FONT}")
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_FOUND)
        set(_local_font_dir "${CMAKE_CURRENT_BINARY_DIR}/local-font")
        execute_process(
            COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/zx_font_to_header.py"
                    "${TRACKER_LOCAL_FONT}" "${PROJECT_SOURCE_DIR}/assets/fonts/torrent_6x7.h"
                    "${_local_font_dir}/local_font_6x7.h" "${TRACKER_LOCAL_FONT_NAME}"
            RESULT_VARIABLE _local_font_result OUTPUT_QUIET)
        if(_local_font_result EQUAL 0)
            target_include_directories(tracker_ui PRIVATE "${_local_font_dir}")
            target_compile_definitions(tracker_ui PRIVATE TRACKER_LOCAL_FONT=1)
            message(STATUS "FONT: ${TRACKER_LOCAL_FONT_NAME} from ${TRACKER_LOCAL_FONT} (a local build: not for release)")
        else()
            message(WARNING "FONT: could not read ${TRACKER_LOCAL_FONT}; Torrent only")
        endif()
    else()
        message(WARNING "FONT: Python 3 is needed to build ${TRACKER_LOCAL_FONT} in; Torrent only")
    endif()
endif()
target_link_libraries(tracker_ui
    PUBLIC tracker_engine tracker_common
    PRIVATE tracker_stb_image_write)
tracker_set_warnings(tracker_ui)
