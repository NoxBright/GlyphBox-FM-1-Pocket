# --- Unit tests (doctest) ---------------------------------------------------
add_executable(tracker_unit_tests
    unit/main.cpp
    unit/test_framebuffer.cpp
    unit/test_layout.cpp
    unit/test_palette.cpp
    unit/test_window_scale.cpp)
target_link_libraries(tracker_unit_tests PRIVATE tracker_ui tracker_platform tracker_doctest)
tracker_set_warnings(tracker_unit_tests)
add_test(NAME unit COMMAND tracker_unit_tests)

# --- Structural checks -----------------------------------------------------
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    add_test(NAME layer_rule
             COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/check_layers.py ${PROJECT_SOURCE_DIR})
else()
    message(WARNING "Python 3 not found: the layer_rule test is disabled")
endif()

# --- Smoke test --------------------------------------------------------------
# The app must open its window, present a few frames and exit cleanly. The
# offscreen video driver lets this run without a visible desktop (CI).
add_test(NAME app_smoke COMMAND tracker --frames 5 --no-vsync)
set_tests_properties(app_smoke PROPERTIES ENVIRONMENT "SDL_VIDEO_DRIVER=offscreen")
