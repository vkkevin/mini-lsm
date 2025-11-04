cmake_minimum_required(VERSION 3.20)

if(WIN32)
    add_definitions(-DUNICODE -D_UNICODE)
    add_compile_options("$<$<CXX_COMPILER_ID:MSVC>:/source-charset:utf-8>")
endif()

project(mini-lsm
    VERSION 1.0.0
    DESCRIPTION "Mini-LSM library"
    LANGUAGES C CXX
)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif()

add_subdirectory(./third_party/fmt)
link_libraries(fmt::fmt)

set(JSON_BuildTests OFF CACHE INTERNAL "")
add_subdirectory(./third_party/nlohmann-json)
link_libraries(nlohmann_json::nlohmann_json)

add_executable(mini_lsm)
set_target_properties(mini_lsm PROPERTIES CXX_STANDARD 23)
target_sources(mini_lsm PRIVATE ./app/mini_lsm.cpp)
target_include_directories(mini_lsm PUBLIC ./src)
# target_compile_options(mini_lsm PUBLIC -fsanitize=leak -fno-omit-frame-pointer)
# target_link_options(mini_lsm PUBLIC -fsanitize=leak -fno-omit-frame-pointer)

enable_testing()
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
add_subdirectory(./third_party/gtest)
add_subdirectory(./test)
