# app: entry point and wiring. Talks to SDL only through tracker_platform.

# The open project and its folders on disk (M1.7). A library so tests can use it.
add_library(tracker_session STATIC session.cpp export_files.cpp screenshots.cpp)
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
# The app icon (decision 0060): its pixels for the window, from tools/icon_to_header.py; on
# Windows also the .ico in the executable, for Explorer and shortcuts.
target_include_directories(tracker PRIVATE ${PROJECT_SOURCE_DIR}/assets/icons)
if(WIN32)
    set(TRACKER_ICON_FILE ${PROJECT_SOURCE_DIR}/assets/icons/glyphbox.ico)
    configure_file(${CMAKE_CURRENT_SOURCE_DIR}/glyphbox.rc.in ${CMAKE_CURRENT_BINARY_DIR}/glyphbox.rc @ONLY)
    target_sources(tracker PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/glyphbox.rc)
    # UTF-8 as the process code page: paths with any characters work (merged with the linker's manifest).
    target_sources(tracker PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/glyphbox.manifest)
endif()
tracker_set_warnings(tracker)

# The app is GlyphBox (decisions 0048 and 0069): GlyphBox.exe on Windows, GlyphBox.app on macOS.
# The CMake targets keep their working names (tracker, tracker_render).
set_target_properties(tracker PROPERTIES OUTPUT_NAME GlyphBox)

# macOS: an app bundle (M5.4). Unsigned: no signing identity in this project yet.
if(APPLE)
    set_target_properties(tracker PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME GlyphBox
        MACOSX_BUNDLE_GUI_IDENTIFIER io.github.noxbright.glyphbox
        MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
        MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION})
    set(TRACKER_RESOURCES_DIR $<TARGET_BUNDLE_CONTENT_DIR:tracker>/Resources)
else()
    set(TRACKER_RESOURCES_DIR $<TARGET_FILE_DIR:tracker>)
endif()

# The demo songs (M5.3) go where the app looks for them (platform::appDir()/demos):
# beside the executable, or in the bundle's Resources folder.
add_custom_command(TARGET tracker POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROJECT_SOURCE_DIR}/assets/demos ${TRACKER_RESOURCES_DIR}/demos
    VERBATIM)


# Headless renderer: a project file in, a WAV out (M1.8). No window, no audio
# device: only the engine and file access.
add_executable(tracker_render render_main.cpp ${PROJECT_SOURCE_DIR}/cmake/realtime_alloc_guard.cpp)
set_target_properties(tracker_render PROPERTIES OUTPUT_NAME glyphbox-render)
target_link_libraries(tracker_render PRIVATE tracker_session tracker_engine tracker_platform)
if(WIN32)
    target_sources(tracker_render PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/glyphbox.manifest)
endif()
tracker_set_warnings(tracker_render)

# Packaging (M5.4): `cpack --config build/<preset>/CPackConfig.cmake -C Release` makes
# GlyphBox-<version>-<system>.zip with the app, glyphbox-render, the demos and the documents.
# The R36S (decision 0071): GlyphBox.sh and a GlyphBox/ folder, for the card's ports folder.
set(TRACKER_PACKAGE_DIR .)
if(TRACKER_R36S)
    set(TRACKER_PACKAGE_DIR GlyphBox)
    install(PROGRAMS ${CMAKE_CURRENT_SOURCE_DIR}/r36s/GlyphBox.sh DESTINATION .)
endif()
if(APPLE)
    install(TARGETS tracker BUNDLE DESTINATION .) # the demos are inside the bundle
    install(TARGETS tracker_render RUNTIME DESTINATION .)
else()
    install(TARGETS tracker tracker_render RUNTIME DESTINATION ${TRACKER_PACKAGE_DIR})
    install(DIRECTORY ${PROJECT_SOURCE_DIR}/assets/demos DESTINATION ${TRACKER_PACKAGE_DIR})
endif()
install(FILES
    ${PROJECT_SOURCE_DIR}/README.md
    ${PROJECT_SOURCE_DIR}/LICENSE
    ${PROJECT_SOURCE_DIR}/THIRD_PARTY.md
    ${PROJECT_SOURCE_DIR}/AI_TRANSPARENCY.md
    ${PROJECT_SOURCE_DIR}/docs/MANUAL.md
    DESTINATION ${TRACKER_PACKAGE_DIR})
