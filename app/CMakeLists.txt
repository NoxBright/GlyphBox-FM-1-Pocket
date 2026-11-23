# app: entry point and wiring. Talks to SDL only through tracker_platform.

# The open project and its folders on disk (M1.7). A library so tests can use it.
add_library(tracker_session STATIC session.cpp export_files.cpp)
target_include_directories(tracker_session PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(tracker_session PUBLIC tracker_ui tracker_engine PRIVATE tracker_platform)
tracker_set_warnings(tracker_session)

# MIDI sync and the app settings (M4.2, M4.6): the parts of the app that talk to
# devices through tracker_platform. A library so tests can use the settings.
add_library(tracker_appcore STATIC midi_sync.cpp app_settings.cpp)
target_include_directories(tracker_appcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(tracker_appcore PUBLIC tracker_session tracker_platform tracker_ui tracker_engine)
tracker_set_warnings(tracker_appcore)

add_executable(tracker
    main.cpp
    ${PROJECT_SOURCE_DIR}/cmake/realtime_alloc_guard.cpp)
target_link_libraries(tracker PRIVATE tracker_appcore tracker_session tracker_platform tracker_ui tracker_engine)
tracker_set_warnings(tracker)

# The demo songs (M5.3) go beside the app, where it looks for them (platform::appDir()/demos).
add_custom_command(TARGET tracker POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROJECT_SOURCE_DIR}/assets/demos $<TARGET_FILE_DIR:tracker>/demos
    VERBATIM)

# Headless renderer: a project file in, a WAV out (M1.8). No window, no audio
# device: only the engine and file access.
add_executable(tracker_render render_main.cpp ${PROJECT_SOURCE_DIR}/cmake/realtime_alloc_guard.cpp)
set_target_properties(tracker_render PROPERTIES OUTPUT_NAME tracker-render)
target_link_libraries(tracker_render PRIVATE tracker_session tracker_engine tracker_platform)
tracker_set_warnings(tracker_render)
