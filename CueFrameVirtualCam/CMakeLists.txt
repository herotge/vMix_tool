cmake_minimum_required(VERSION 3.20)
project(CueFrameVirtualCam LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(CueFrameVirtualCam SHARED
    CueFrameVirtualCam.cpp
    CueFrameVirtualCam.h
    CueFrameVirtualCam.def
)

target_compile_definitions(CueFrameVirtualCam PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
)

# DirectShow filters use the .ax extension
set_target_properties(CueFrameVirtualCam PROPERTIES
    SUFFIX ".ax"
    PREFIX ""
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
)

target_link_libraries(CueFrameVirtualCam PRIVATE
    strmiids
    ole32
    oleaut32
    advapi32
    user32
    uuid
    winmm
)
