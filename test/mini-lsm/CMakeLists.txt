add_executable(mini-lsm mini-lsm.cpp bloom.cpp)
set_target_properties(mini-lsm PROPERTIES CXX_STANDARD 23)
target_include_directories(mini-lsm
    PRIVATE ../../third_party/gtest/googletest/include
    PRIVATE ../../src
    PRIVATE .
)
target_link_libraries(mini-lsm PRIVATE gtest gtest_main)
add_test(NAME mini-lsm COMMAND $<TARGET_FILE:mini-lsm>)
