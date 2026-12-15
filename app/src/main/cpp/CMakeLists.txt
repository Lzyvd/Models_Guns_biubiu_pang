cmake_minimum_required(VERSION 3.22.1)
project(gunsim CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(gunsim SHARED
    android/jni.cpp
    core/glutil.cpp
    core/renderer.cpp
    core/gunscene.cpp)

target_include_directories(gunsim PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_compile_options(gunsim PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-unused-variable)
target_link_libraries(gunsim android log EGL GLESv3)
