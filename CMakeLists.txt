cmake_minimum_required(VERSION 3.18)
project(HindEngine LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(HIND_BUILD_TESTS "Build unit tests" ON)

add_subdirectory(engine)

if(HIND_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
