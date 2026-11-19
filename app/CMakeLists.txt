# app: entry point and wiring. Talks to SDL only through tracker_platform.
add_executable(tracker
    main.cpp
    ${PROJECT_SOURCE_DIR}/cmake/realtime_alloc_guard.cpp)
target_link_libraries(tracker PRIVATE tracker_platform tracker_ui tracker_engine)
tracker_set_warnings(tracker)
