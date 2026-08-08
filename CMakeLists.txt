cmake_minimum_required(VERSION 3.21)

project(SystemTrayAppTemplate VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# A self-contained Windows executable. Windows system DLLs remain OS-provided.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING "" FORCE)
endif()

include(FetchContent)

set(FLTK_BUILD_TEST OFF CACHE BOOL "" FORCE)
set(FLTK_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FLTK_BUILD_FLUID OFF CACHE BOOL "" FORCE)
set(FLTK_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(FLTK_MSVC_RUNTIME_DLL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    fltk
    GIT_REPOSITORY https://github.com/fltk/fltk.git
    GIT_TAG release-1.4.2
    GIT_SHALLOW TRUE
)
FetchContent_Declare(
    sqlite
    URL https://www.sqlite.org/2026/sqlite-amalgamation-3530300.zip
)
FetchContent_MakeAvailable(fltk)

FetchContent_GetProperties(sqlite)
if(NOT sqlite_POPULATED)
    FetchContent_Populate(sqlite)
endif()
file(GLOB SQLITE_SOURCES "${sqlite_SOURCE_DIR}/sqlite3.c")
if(NOT SQLITE_SOURCES)
    file(GLOB SQLITE_SOURCES "${sqlite_SOURCE_DIR}/*/sqlite3.c")
endif()
add_library(sqlite3 STATIC ${SQLITE_SOURCES})
get_filename_component(SQLITE_INCLUDE_DIR "${SQLITE_SOURCES}" DIRECTORY)
target_include_directories(sqlite3 PUBLIC "${SQLITE_INCLUDE_DIR}")
target_compile_definitions(sqlite3 PRIVATE SQLITE_THREADSAFE=1 SQLITE_OMIT_LOAD_EXTENSION)

add_executable(SystemTrayAppTemplate WIN32 src/main.cpp src/app.rc)
target_link_libraries(SystemTrayAppTemplate PRIVATE
    fltk::fltk
    sqlite3
    comctl32
    shell32
    user32
    gdi32
    ole32
    advapi32
)

if(MSVC)
    target_compile_options(SystemTrayAppTemplate PRIVATE /W4 /permissive- /utf-8)
endif()

set_target_properties(SystemTrayAppTemplate PROPERTIES
    OUTPUT_NAME "SystemTrayAppTemplate"
    VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:SystemTrayAppTemplate>"
)
