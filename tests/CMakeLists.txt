add_executable(TimerToolBuildTests
    build_setup_tests.cpp
    domain_tests.cpp
    repository_tests.cpp
)
target_link_libraries(TimerToolBuildTests PRIVATE
    Catch2::Catch2WithMain
    timer_tool_core
)

include(Catch)
catch_discover_tests(TimerToolBuildTests)
