#include "command_launcher.hpp"

#include <filesystem>
#include <cwctype>
#include <sstream>

namespace timer_tool {
namespace {

std::wstring quote(const std::wstring& value) {
    return L"\"" + value + L"\"";
}

std::string windowsError(DWORD error) {
    wchar_t* rawMessage = nullptr;
    const DWORD length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                            FORMAT_MESSAGE_IGNORE_INSERTS,
                                        nullptr, error, 0, reinterpret_cast<wchar_t*>(&rawMessage), 0, nullptr);
    const std::wstring message = length && rawMessage ? std::wstring{rawMessage, length} : L"Windows error";
    if (rawMessage) {
        LocalFree(rawMessage);
    }
    return wideToUtf8(message) + " (" + std::to_string(error) + ')';
}

std::wstring lowerExtension(const std::filesystem::path& path) {
    auto extension = path.extension().wstring();
    for (auto& character : extension) {
        character = static_cast<wchar_t>(std::towlower(character));
    }
    return extension;
}

} // namespace

CommandLauncher::~CommandLauncher() {
    for (const auto& process : runningProcesses_) {
        CloseHandle(process.process);
    }
}

std::string CommandLauncher::launch(ItemType itemType, std::int64_t itemId, const CommandConfig& command) {
    if (!command.isEnabled) {
        return {};
    }

    const auto expandedTarget = expandEnvironment(utf8ToWide(command.target));
    const auto targetPath = std::filesystem::path{expandedTarget};
    const auto extension = lowerExtension(targetPath);
    std::wstring executable;
    std::wstring commandLine;

    if (extension == L".exe") {
        executable = expandedTarget;
        commandLine = quote(expandedTarget);
        if (!command.arguments.empty()) {
            commandLine += L' ' + utf8ToWide(command.arguments);
        }
    } else if (extension == L".bat" || extension == L".cmd") {
        wchar_t systemDirectory[MAX_PATH]{};
        GetSystemDirectoryW(systemDirectory, MAX_PATH);
        executable = std::filesystem::path{systemDirectory} / L"cmd.exe";
        commandLine = quote(executable) + L" /d /s /c \"" + quote(expandedTarget);
        if (!command.arguments.empty()) {
            commandLine += L' ' + utf8ToWide(command.arguments);
        }
        commandLine += L"\"";
    } else if (extension == L".ps1") {
        wchar_t systemDirectory[MAX_PATH]{};
        GetSystemDirectoryW(systemDirectory, MAX_PATH);
        executable = std::filesystem::path{systemDirectory} / L"WindowsPowerShell\\v1.0\\powershell.exe";
        commandLine = quote(executable) + L" -NoProfile -File " + quote(expandedTarget);
        if (!command.arguments.empty()) {
            commandLine += L' ' + utf8ToWide(command.arguments);
        }
    } else {
        return "Unsupported command type.";
    }

    const auto workingDirectory = command.workingDirectory.empty()
                                      ? targetPath.parent_path().wstring()
                                      : expandEnvironment(utf8ToWide(command.workingDirectory));
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = command.shouldShowWindow ? SW_SHOWNORMAL : SW_HIDE;
    PROCESS_INFORMATION process{};
    std::vector<wchar_t> writableCommandLine(commandLine.begin(), commandLine.end());
    writableCommandLine.push_back(L'\0');

    const DWORD creationFlags = command.shouldShowWindow ? 0 : CREATE_NO_WINDOW;
    if (!CreateProcessW(executable.c_str(), writableCommandLine.data(), nullptr, nullptr, FALSE, creationFlags, nullptr,
                        workingDirectory.empty() ? nullptr : workingDirectory.c_str(), &startup, &process)) {
        return windowsError(GetLastError());
    }

    CloseHandle(process.hThread);
    runningProcesses_.push_back({itemType, itemId, process.hProcess});
    return {};
}

std::vector<CommandResult> CommandLauncher::takeCompleted() {
    std::vector<CommandResult> completed;
    auto iterator = runningProcesses_.begin();
    while (iterator != runningProcesses_.end()) {
        DWORD exitCode = STILL_ACTIVE;
        if (!GetExitCodeProcess(iterator->process, &exitCode) || exitCode != STILL_ACTIVE) {
            CommandResult result;
            result.itemType = iterator->itemType;
            result.itemId = iterator->itemId;
            result.didLaunch = true;
            result.exitCode = exitCode;
            if (exitCode != 0) {
                result.error = "Command exited with code " + std::to_string(exitCode) + '.';
            }
            CloseHandle(iterator->process);
            iterator = runningProcesses_.erase(iterator);
            completed.push_back(std::move(result));
        } else {
            ++iterator;
        }
    }
    return completed;
}

std::wstring utf8ToWide(const std::string& value) {
    if (value.empty()) {
        return {};
    }
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.c_str(), -1, nullptr, 0);
    if (length <= 1) {
        return {};
    }
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.c_str(), -1, result.data(), length);
    result.resize(static_cast<std::size_t>(length - 1));
    return result;
}

std::string wideToUtf8(const std::wstring& value) {
    if (value.empty()) {
        return {};
    }
    const int length = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (length <= 1) {
        return {};
    }
    std::string result(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, result.data(), length, nullptr, nullptr);
    result.resize(static_cast<std::size_t>(length - 1));
    return result;
}

std::wstring expandEnvironment(const std::wstring& value) {
    if (value.empty()) {
        return {};
    }
    const DWORD length = ExpandEnvironmentStringsW(value.c_str(), nullptr, 0);
    if (length == 0) {
        return value;
    }
    std::wstring result(length, L'\0');
    ExpandEnvironmentStringsW(value.c_str(), result.data(), length);
    result.resize(length - 1);
    return result;
}

} // namespace timer_tool
