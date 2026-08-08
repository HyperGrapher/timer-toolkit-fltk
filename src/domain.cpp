#include "domain.hpp"

#include <algorithm>
#include <array>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace timer_tool {
namespace {

std::tm localTime(EpochMillis epochMillis) {
    const auto seconds = static_cast<std::time_t>(epochMillis / 1000);
    std::tm local{};
    localtime_s(&local, &seconds);
    return local;
}

EpochMillis toEpochMillis(std::tm local) {
    local.tm_isdst = -1;
    const auto value = std::mktime(&local);
    if (value == static_cast<std::time_t>(-1)) {
        return 0;
    }
    return static_cast<EpochMillis>(value) * 1000;
}

std::tm dateAtTime(const std::tm& date, const Alarm& alarm) {
    std::tm result = date;
    result.tm_hour = alarm.hour;
    result.tm_min = alarm.minute;
    result.tm_sec = alarm.second;
    result.tm_isdst = -1;
    return result;
}

} // namespace

EpochMillis currentEpochMillis() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string formatDuration(std::int64_t totalSeconds, bool showHundredths, std::int64_t hundredths) {
    totalSeconds = std::max<std::int64_t>(0, totalSeconds);
    const auto hours = totalSeconds / 3600;
    const auto minutes = (totalSeconds % 3600) / 60;
    const auto seconds = totalSeconds % 60;

    std::ostringstream text;
    text << std::setfill('0') << std::setw(2) << hours << ':' << std::setw(2) << minutes << ':'
         << std::setw(2) << seconds;
    if (showHundredths) {
        text << '.' << std::setw(2) << std::clamp<std::int64_t>(hundredths, 0, 99);
    }
    return text.str();
}

std::string formatLocalDateTime(EpochMillis epochMillis) {
    if (epochMillis <= 0) {
        return "Not scheduled";
    }
    const auto local = localTime(epochMillis);
    std::ostringstream text;
    text << std::put_time(&local, "%Y-%m-%d %H:%M:%S");
    return text.str();
}

std::string alarmRecurrenceSummary(const Alarm& alarm) {
    if (alarm.mode == AlarmMode::nextOccurrence) {
        return "Next occurrence";
    }
    if (alarm.mode == AlarmMode::specificDate) {
        std::ostringstream text;
        text << std::setfill('0') << std::setw(4) << alarm.year << '-' << std::setw(2) << alarm.month << '-'
             << std::setw(2) << alarm.day;
        return text.str();
    }

    constexpr std::array<const char*, 7> names{"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    std::ostringstream text;
    bool isFirst = true;
    for (unsigned index = 0; index < names.size(); ++index) {
        if ((alarm.weekdayMask & (1U << index)) == 0) {
            continue;
        }
        if (!isFirst) {
            text << ", ";
        }
        text << names[index];
        isFirst = false;
    }
    return isFirst ? "No weekdays" : text.str();
}

std::string makeOccurrenceKey(EpochMillis epochMillis) {
    const auto local = localTime(epochMillis);
    std::ostringstream key;
    key << std::put_time(&local, "%Y-%m-%dT%H:%M:%S");
    return key.str();
}

std::optional<EpochMillis> calculateNextOccurrence(const Alarm& alarm, EpochMillis now) {
    if (!alarm.isEnabled) {
        return std::nullopt;
    }

    const auto currentLocal = localTime(now);
    if (alarm.mode == AlarmMode::specificDate) {
        std::tm requested{};
        requested.tm_year = alarm.year - 1900;
        requested.tm_mon = alarm.month - 1;
        requested.tm_mday = alarm.day;
        requested.tm_hour = alarm.hour;
        requested.tm_min = alarm.minute;
        requested.tm_sec = alarm.second;
        const auto candidate = toEpochMillis(requested);
        const auto normalized = localTime(candidate);
        const bool isSameDate = normalized.tm_year == requested.tm_year && normalized.tm_mon == requested.tm_mon &&
                                normalized.tm_mday == requested.tm_mday;
        if (isSameDate && candidate > now) {
            return candidate;
        }
        return std::nullopt;
    }

    if (alarm.mode == AlarmMode::nextOccurrence) {
        auto candidateLocal = dateAtTime(currentLocal, alarm);
        auto candidate = toEpochMillis(candidateLocal);
        if (candidate <= now) {
            candidateLocal.tm_mday += 1;
            candidate = toEpochMillis(candidateLocal);
        }
        return candidate > 0 ? std::optional<EpochMillis>{candidate} : std::nullopt;
    }

    for (int dayOffset = 0; dayOffset <= 7; ++dayOffset) {
        auto candidateDate = currentLocal;
        candidateDate.tm_mday += dayOffset;
        candidateDate.tm_hour = 12;
        candidateDate.tm_min = 0;
        candidateDate.tm_sec = 0;
        const auto normalizedMidday = toEpochMillis(candidateDate);
        if (normalizedMidday <= 0) {
            continue;
        }
        const auto normalizedDate = localTime(normalizedMidday);
        if ((alarm.weekdayMask & (1U << normalizedDate.tm_wday)) == 0) {
            continue;
        }
        const auto candidate = toEpochMillis(dateAtTime(normalizedDate, alarm));
        if (candidate > now) {
            return candidate;
        }
    }
    return std::nullopt;
}

std::int64_t timerRemainingSeconds(const Timer& timer, EpochMillis now) {
    if (timer.state == TimerState::paused) {
        return std::max<std::int64_t>(0, timer.remainingSeconds);
    }
    if (timer.state == TimerState::completed) {
        return 0;
    }
    const auto remainingMilliseconds = timer.deadline - now;
    if (remainingMilliseconds <= 0) {
        return 0;
    }
    return (remainingMilliseconds + 999) / 1000;
}

std::string defaultItemName(ItemType itemType, int existingCount) {
    const std::string base = itemType == ItemType::timer ? "Timer" : "Alarm";
    if (existingCount == 0) {
        return base;
    }
    return base + ' ' + std::to_string(existingCount + 1);
}

} // namespace timer_tool
