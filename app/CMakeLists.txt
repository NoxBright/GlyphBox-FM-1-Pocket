# app: entry point and wiring. Talks to SDL only through tracker_platform.
add_executable(tracker
    main.cpp)
target_link_libraries(tracker PRIVATE tracker_platform tracker_ui tracker_engine)
tracker_set_warnings(tracker)
