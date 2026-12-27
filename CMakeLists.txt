cmake_minimum_required(VERSION 3.21)
project(SprintBump VERSION 1.6.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_VR OFF CACHE BOOL "" FORCE)
add_subdirectory(extern/CommonLibSSE-NG EXCLUDE_FROM_ALL)
include(extern/CommonLibSSE-NG/cmake/CommonLibSSE.cmake)

add_commonlibsse_plugin(${PROJECT_NAME}
    SOURCES
        src/main.cpp
        src/Settings.cpp
        src/Bump.cpp
        src/React.cpp
        src/Menu.cpp
        src/Sway.cpp
        src/Sounds.cpp
)

target_include_directories(${PROJECT_NAME} PRIVATE src include)
target_precompile_headers(${PROJECT_NAME} PRIVATE src/PCH.h)
# Sounds.cpp подключает Windows API, его нельзя смешивать с заголовками CommonLib
set_source_files_properties(src/Sounds.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_link_libraries(${PROJECT_NAME} PRIVATE xaudio2.lib ole32.lib)
target_compile_options(${PROJECT_NAME} PRIVATE /utf-8)
