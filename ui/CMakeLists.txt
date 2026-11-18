# ui: framebuffer, font, views, input actions.
# May depend on engine. Must not depend on SDL, platform or app (DESIGN.md §5.1).
add_library(tracker_ui STATIC
    src/framebuffer.cpp
    src/palette.cpp
    src/test_screen.cpp)
target_include_directories(tracker_ui PUBLIC include)
target_link_libraries(tracker_ui PUBLIC tracker_engine)
tracker_set_warnings(tracker_ui)
