# common: plain shared types (no logic, no dependencies, header-only).
# Every layer may include it; it may include only the C++ standard library.
add_library(tracker_common INTERFACE)
target_include_directories(tracker_common INTERFACE include)
target_compile_features(tracker_common INTERFACE cxx_std_20)
