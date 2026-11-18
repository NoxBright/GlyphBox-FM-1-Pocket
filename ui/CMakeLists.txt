# ui: framebuffer, font, views, input actions.
# May depend on engine. Must not depend on SDL, platform or app (DESIGN.md §5.1).
add_library(tracker_ui STATIC
    src/font.cpp
    src/framebuffer.cpp
    src/mock_screens.cpp
    src/palette.cpp
    src/png.cpp
    src/test_screen.cpp
    src/text.cpp
    src/widgets.cpp)
target_include_directories(tracker_ui PUBLIC include)
# Generated glyph table (tools/ttf_to_glyphs.py), private to the font code.
target_include_directories(tracker_ui PRIVATE "${PROJECT_SOURCE_DIR}/assets/fonts")
target_link_libraries(tracker_ui
    PUBLIC tracker_engine
    PRIVATE tracker_stb_image_write)
tracker_set_warnings(tracker_ui)
