cmake_minimum_required(VERSION 3.18)
project(hindjni LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# نواة المحرك نفسها المختبرة على الحاسوب
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../../../engine hind_engine_build)

add_library(hindjni SHARED jni_bridge.cpp)
target_link_libraries(hindjni PRIVATE hind_render hind_engine log)
