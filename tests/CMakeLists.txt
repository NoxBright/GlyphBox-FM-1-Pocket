# Unit tests (doctest) arrive in M0.7. For now: structural checks.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    add_test(NAME layer_rule
             COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tools/check_layers.py ${PROJECT_SOURCE_DIR})
else()
    message(WARNING "Python 3 not found: the layer_rule test is disabled")
endif()

# The app must start, link SDL, and init/quit cleanly.
add_test(NAME app_smoke COMMAND tracker)
