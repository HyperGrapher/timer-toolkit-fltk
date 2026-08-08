#include "repository.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <filesystem>

#include <sqlite3.h>

using namespace timer_tool;

namespace {

class TemporaryRepositoryDirectory {
public:
    TemporaryRepositoryDirectory() {
        const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() / ("TimerToolTests-" + std::to_string(unique));
    }

    ~TemporaryRepositoryDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    [[nodiscard]] const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

} // namespace

TEST_CASE("timers persist and scheduling reset preserves settings") {
    TemporaryRepositoryDirectory temporary;
    Repository repository{temporary.path()};
    repository.setSetting("volume", "37");

    Timer timer;
    timer.name = "Tea";
    timer.durationSeconds = 180;
    timer.remainingSeconds = 180;
    timer.deadline = currentEpochMillis() + 180'000;
    timer.state = TimerState::running;
    timer.creationOrder = repository.nextCreationOrder();
    repository.saveTimer(timer);

    const auto loaded = repository.loadTimers();
    REQUIRE(loaded.size() == 1);
    CHECK(loaded.front().name == "Tea");
    CHECK(loaded.front().durationSeconds == 180);

    repository.clearSchedulingData();
    CHECK(repository.loadTimers().empty());
    CHECK(repository.setting("volume", "80") == "37");
}

TEST_CASE("pending completion command state persists") {
    TemporaryRepositoryDirectory temporary;
    Repository repository{temporary.path()};
    Completion completion;
    completion.itemType = ItemType::alarm;
    completion.itemId = 12;
    completion.name = "Wake";
    completion.command.isEnabled = true;
    completion.command.target = "example.exe";
    completion.isCommandProcessed = true;
    completion.createdAt = currentEpochMillis();
    repository.saveCompletion(completion);

    const auto loaded = repository.loadCompletions();
    REQUIRE(loaded.size() == 1);
    CHECK(loaded.front().name == "Wake");
    CHECK(loaded.front().isCommandProcessed);
}

TEST_CASE("reset removes alarms and pending completions") {
    TemporaryRepositoryDirectory temporary;
    Repository repository{temporary.path()};

    Alarm alarm;
    alarm.name = "Meeting";
    alarm.hour = 12;
    alarm.mode = AlarmMode::nextOccurrence;
    alarm.isEnabled = true;
    alarm.nextOccurrence = currentEpochMillis() + 60'000;
    alarm.creationOrder = repository.nextCreationOrder();
    repository.saveAlarm(alarm);

    Completion completion;
    completion.itemType = ItemType::alarm;
    completion.itemId = alarm.id;
    completion.name = alarm.name;
    completion.createdAt = currentEpochMillis();
    repository.saveCompletion(completion);

    repository.clearSchedulingData();
    CHECK(repository.loadAlarms().empty());
    CHECK(repository.loadCompletions().empty());
}

TEST_CASE("an incompatible scheduling schema is recreated without deleting settings") {
    TemporaryRepositoryDirectory temporary;
    {
        Repository repository{temporary.path()};
        repository.setSetting("default_sound", "keep.wav");
    }

    sqlite3* database = nullptr;
    REQUIRE(sqlite3_open((temporary.path() / "scheduling.db").string().c_str(), &database) == SQLITE_OK);
    REQUIRE(sqlite3_exec(database, "PRAGMA user_version=99;", nullptr, nullptr, nullptr) == SQLITE_OK);
    sqlite3_close(database);

    Repository recreated{temporary.path()};
    CHECK(recreated.loadTimers().empty());
    CHECK(recreated.loadAlarms().empty());
    CHECK(recreated.setting("default_sound", "") == "keep.wav");
}
