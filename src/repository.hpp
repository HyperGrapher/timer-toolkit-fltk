#pragma once

#include "domain.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace timer_tool {

class Repository {
public:
    explicit Repository(std::filesystem::path applicationDirectory = {});

    [[nodiscard]] std::vector<Timer> loadTimers() const;
    [[nodiscard]] std::vector<Alarm> loadAlarms() const;
    [[nodiscard]] std::vector<Completion> loadCompletions() const;

    std::int64_t saveTimer(Timer& timer) const;
    std::int64_t saveAlarm(Alarm& alarm) const;
    std::int64_t saveCompletion(Completion& completion) const;
    void deleteTimer(std::int64_t id) const;
    void deleteAlarm(std::int64_t id) const;
    void deleteCompletion(std::int64_t id) const;
    void clearSchedulingData() const;

    [[nodiscard]] std::int64_t nextCreationOrder() const;
    [[nodiscard]] std::string setting(const std::string& key, const std::string& fallback) const;
    void setSetting(const std::string& key, const std::string& value) const;
    [[nodiscard]] const std::filesystem::path& applicationDirectory() const;

private:
    std::filesystem::path applicationDirectory_;
    std::filesystem::path schedulingPath_;
    std::filesystem::path settingsPath_;

    void initializeSchedulingDatabase();
    void initializeSettingsDatabase() const;
};

} // namespace timer_tool
