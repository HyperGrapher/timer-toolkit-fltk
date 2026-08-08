#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

namespace timer_tool {

using EpochMillis = std::int64_t;

enum class ItemType {
    timer,
    alarm,
};

enum class TimerState {
    running,
    paused,
    completed,
};

enum class AlarmMode {
    nextOccurrence,
    specificDate,
    selectedWeekdays,
};

struct CommandConfig {
    bool isEnabled{};
    std::string target;
    std::string arguments;
    std::string workingDirectory;
    bool shouldShowWindow{};
};

struct Timer {
    std::int64_t id{};
    std::string name;
    std::int64_t durationSeconds{};
    std::int64_t remainingSeconds{};
    EpochMillis deadline{};
    TimerState state{TimerState::running};
    std::string soundPath;
    CommandConfig command;
    std::string commandError;
    std::int64_t creationOrder{};
};

struct Alarm {
    std::int64_t id{};
    std::string name;
    int hour{};
    int minute{};
    int second{};
    AlarmMode mode{AlarmMode::nextOccurrence};
    int year{};
    int month{};
    int day{};
    unsigned weekdayMask{};
    bool isEnabled{true};
    EpochMillis nextOccurrence{};
    std::string lastOccurrenceKey;
    std::string soundPath;
    CommandConfig command;
    std::string commandError;
    std::int64_t creationOrder{};
};

struct Completion {
    std::int64_t id{};
    ItemType itemType{ItemType::timer};
    std::int64_t itemId{};
    std::string name;
    std::string soundPath;
    CommandConfig command;
    bool isCommandProcessed{};
    EpochMillis createdAt{};
};

[[nodiscard]] EpochMillis currentEpochMillis();
[[nodiscard]] std::string formatDuration(std::int64_t totalSeconds, bool showHundredths = false,
                                         std::int64_t hundredths = 0);
[[nodiscard]] std::string formatLocalDateTime(EpochMillis epochMillis);
[[nodiscard]] std::string alarmRecurrenceSummary(const Alarm& alarm);
[[nodiscard]] std::string makeOccurrenceKey(EpochMillis epochMillis);
[[nodiscard]] std::optional<EpochMillis> calculateNextOccurrence(const Alarm& alarm, EpochMillis now);
[[nodiscard]] std::int64_t timerRemainingSeconds(const Timer& timer, EpochMillis now);
[[nodiscard]] std::string defaultItemName(ItemType itemType, int existingCount);

} // namespace timer_tool
