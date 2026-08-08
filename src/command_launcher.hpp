#pragma once

#include "domain.hpp"

#define NOMINMAX
#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace timer_tool {

struct CommandResult {
    ItemType itemType{ItemType::timer};
    std::int64_t itemId{};
    bool didLaunch{};
    DWORD exitCode{};
    std::string error;
};

class CommandLauncher {
public:
    CommandLauncher() = default;
    ~CommandLauncher();

    CommandLauncher(const CommandLauncher&) = delete;
    CommandLauncher& operator=(const CommandLauncher&) = delete;

    [[nodiscard]] std::string launch(ItemType itemType, std::int64_t itemId, const CommandConfig& command);
    [[nodiscard]] std::vector<CommandResult> takeCompleted();

private:
    struct RunningProcess {
        ItemType itemType{ItemType::timer};
        std::int64_t itemId{};
        HANDLE process{};
    };

    std::vector<RunningProcess> runningProcesses_;
};

[[nodiscard]] std::wstring utf8ToWide(const std::string& value);
[[nodiscard]] std::string wideToUtf8(const std::wstring& value);
[[nodiscard]] std::wstring expandEnvironment(const std::wstring& value);

} // namespace timer_tool
