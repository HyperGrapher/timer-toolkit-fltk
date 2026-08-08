cmake_minimum_required(VERSION 3.25)

project(TimerTool VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# A self-contained Windows executable. Windows system DLLs remain OS-provided.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING "" FORCE)
    add_compile_options(/Zc:__cplusplus)
endif()

include(FetchContent)
include(CTest)

find_package(unofficial-sqlite3 CONFIG REQUIRED)

find_path(MINIAUDIO_INCLUDE_DIR NAMES miniaudio.h REQUIRED)
add_library(timer_tool_miniaudio INTERFACE)
target_include_directories(timer_tool_miniaudio INTERFACE "${MINIAUDIO_INCLUDE_DIR}")

if(BUILD_TESTING)
    find_package(Catch2 3 CONFIG REQUIRED)
endif()

set(FLTK_BUILD_TEST OFF CACHE BOOL "" FORCE)
set(FLTK_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FLTK_BUILD_FLUID OFF CACHE BOOL "" FORCE)
set(FLTK_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(FLTK_MSVC_RUNTIME_DLL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    fltk
    GIT_REPOSITORY https://github.com/fltk/fltk.git
    GIT_TAG release-1.4.5
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(fltk)

add_library(timer_tool_core STATIC
    src/audio_player.cpp
    src/command_launcher.cpp
    src/domain.cpp
    src/repository.cpp
)
target_include_directories(timer_tool_core PUBLIC src)
target_link_libraries(timer_tool_core PUBLIC
    unofficial::sqlite3::sqlite3
    timer_tool_miniaudio
    shell32
    ole32
)

add_executable(TimerTool WIN32 src/main.cpp src/app.rc)
target_link_libraries(TimerTool PRIVATE
    fltk::fltk
    timer_tool_core
    comctl32
    shell32
    user32
    gdi32
    ole32
    advapi32
)

if(MSVC)
    target_compile_options(timer_tool_core PRIVATE /W4 /permissive- /utf-8)
    target_compile_options(TimerTool PRIVATE /W4 /permissive- /utf-8)
endif()

set_target_properties(TimerTool PROPERTIES
    OUTPUT_NAME "TimerTool"
    VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:TimerTool>"
)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
