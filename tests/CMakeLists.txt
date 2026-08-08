add_executable(TimerToolBuildTests build_setup_tests.cpp)
target_link_libraries(TimerToolBuildTests PRIVATE
    Catch2::Catch2WithMain
    unofficial::sqlite3::sqlite3
    timer_tool_miniaudio
)

include(Catch)
catch_discover_tests(TimerToolBuildTests)
