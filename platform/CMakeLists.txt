# platform: window, audio device, input devices, MIDI ports, filesystem, clock.
# The only library that links SDL. SDL is PRIVATE, so SDL headers never leak
# into the public interface or into any other layer (DESIGN.md §5.1).
add_library(tracker_platform STATIC
    src/audio.cpp
    src/files.cpp
    src/input.cpp
    src/midi.cpp
    src/platform.cpp
    src/window.cpp)
target_include_directories(tracker_platform PUBLIC include)
target_link_libraries(tracker_platform
    PUBLIC tracker_common
    PRIVATE tracker_engine
    PRIVATE SDL3::SDL3-static
    PRIVATE tracker_rtmidi) # MIDI ports (M4.2), PRIVATE like SDL
if(WIN32)
    target_link_libraries(tracker_platform PRIVATE dwmapi) # square window corners on Windows 11
endif()
tracker_set_warnings(tracker_platform)
