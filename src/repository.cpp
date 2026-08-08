#include "repository.hpp"

#define NOMINMAX
#include <windows.h>
#include <shlobj.h>

#include <sqlite3.h>

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace timer_tool {
namespace {

constexpr int kSchedulingSchemaVersion = 1;

class Connection {
public:
    explicit Connection(const std::filesystem::path& path) {
        if (sqlite3_open_v2(path.string().c_str(), &database_,
                            SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr) != SQLITE_OK) {
            const std::string message = database_ ? sqlite3_errmsg(database_) : "Unable to open SQLite database";
            if (database_) {
                sqlite3_close(database_);
                database_ = nullptr;
            }
            throw std::runtime_error(message);
        }
        sqlite3_busy_timeout(database_, 3000);
    }

    ~Connection() {
        if (database_) {
            sqlite3_close(database_);
        }
    }

    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    [[nodiscard]] sqlite3* get() const { return database_; }

    void execute(std::string_view sql) const {
        char* rawError = nullptr;
        if (sqlite3_exec(database_, sql.data(), nullptr, nullptr, &rawError) != SQLITE_OK) {
            const std::string message = rawError ? rawError : "SQLite statement failed";
            sqlite3_free(rawError);
            throw std::runtime_error(message);
        }
    }

private:
    sqlite3* database_{};
};

class Statement {
public:
    Statement(sqlite3* database, const char* sql) {
        if (sqlite3_prepare_v2(database, sql, -1, &statement_, nullptr) != SQLITE_OK) {
            throw std::runtime_error(sqlite3_errmsg(database));
        }
    }

    ~Statement() {
        if (statement_) {
            sqlite3_finalize(statement_);
        }
    }

    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    void bind(int index, std::int64_t value) const { sqlite3_bind_int64(statement_, index, value); }
    void bind(int index, int value) const { sqlite3_bind_int(statement_, index, value); }
    void bind(int index, bool value) const { sqlite3_bind_int(statement_, index, value ? 1 : 0); }
    void bind(int index, const std::string& value) const {
        sqlite3_bind_text(statement_, index, value.c_str(), -1, SQLITE_TRANSIENT);
    }

    [[nodiscard]] bool next() const { return sqlite3_step(statement_) == SQLITE_ROW; }

    void finish() const {
        if (sqlite3_step(statement_) != SQLITE_DONE) {
            throw std::runtime_error(sqlite3_errmsg(sqlite3_db_handle(statement_)));
        }
    }

    [[nodiscard]] std::int64_t integer64(int column) const { return sqlite3_column_int64(statement_, column); }
    [[nodiscard]] int integer(int column) const { return sqlite3_column_int(statement_, column); }
    [[nodiscard]] std::string text(int column) const {
        const auto* value = sqlite3_column_text(statement_, column);
        return value ? reinterpret_cast<const char*>(value) : "";
    }

private:
    sqlite3_stmt* statement_{};
};

std::filesystem::path defaultApplicationDirectory() {
    PWSTR rawPath = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &rawPath))) {
        throw std::runtime_error("Unable to resolve LocalAppData");
    }
    std::filesystem::path path{rawPath};
    CoTaskMemFree(rawPath);
    return path / L"TimerTool";
}

void bindCommand(const Statement& statement, int firstIndex, const CommandConfig& command) {
    statement.bind(firstIndex, command.isEnabled);
    statement.bind(firstIndex + 1, command.target);
    statement.bind(firstIndex + 2, command.arguments);
    statement.bind(firstIndex + 3, command.workingDirectory);
    statement.bind(firstIndex + 4, command.shouldShowWindow);
}

CommandConfig readCommand(const Statement& statement, int firstColumn) {
    CommandConfig command;
    command.isEnabled = statement.integer(firstColumn) != 0;
    command.target = statement.text(firstColumn + 1);
    command.arguments = statement.text(firstColumn + 2);
    command.workingDirectory = statement.text(firstColumn + 3);
    command.shouldShowWindow = statement.integer(firstColumn + 4) != 0;
    return command;
}

void removeDatabaseFiles(const std::filesystem::path& path) {
    std::error_code error;
    std::filesystem::remove(path, error);
    std::filesystem::remove(path.string() + "-wal", error);
    std::filesystem::remove(path.string() + "-shm", error);
}

} // namespace

Repository::Repository(std::filesystem::path applicationDirectory)
    : applicationDirectory_(applicationDirectory.empty() ? defaultApplicationDirectory()
                                                         : std::move(applicationDirectory)),
      schedulingPath_(applicationDirectory_ / L"scheduling.db"), settingsPath_(applicationDirectory_ / L"settings.db") {
    std::filesystem::create_directories(applicationDirectory_);
    initializeSchedulingDatabase();
    initializeSettingsDatabase();
}

void Repository::initializeSchedulingDatabase() {
    bool shouldRecreate = false;
    if (std::filesystem::exists(schedulingPath_)) {
        Connection existing{schedulingPath_};
        Statement version{existing.get(), "PRAGMA user_version;"};
        shouldRecreate = !version.next() || version.integer(0) != kSchedulingSchemaVersion;
    }
    if (shouldRecreate) {
        removeDatabaseFiles(schedulingPath_);
    }

    Connection database{schedulingPath_};
    database.execute("PRAGMA journal_mode=WAL;");
    database.execute("PRAGMA synchronous=FULL;");
    database.execute(
        "CREATE TABLE IF NOT EXISTS timers("
        "id INTEGER PRIMARY KEY, name TEXT NOT NULL, duration_seconds INTEGER NOT NULL, "
        "remaining_seconds INTEGER NOT NULL, deadline INTEGER NOT NULL, state INTEGER NOT NULL, "
        "sound_path TEXT NOT NULL, command_enabled INTEGER NOT NULL, command_target TEXT NOT NULL, "
        "command_arguments TEXT NOT NULL, command_working_directory TEXT NOT NULL, "
        "command_show_window INTEGER NOT NULL, command_error TEXT NOT NULL, creation_order INTEGER NOT NULL);"
        "CREATE TABLE IF NOT EXISTS alarms("
        "id INTEGER PRIMARY KEY, name TEXT NOT NULL, hour INTEGER NOT NULL, minute INTEGER NOT NULL, "
        "second INTEGER NOT NULL, mode INTEGER NOT NULL, year INTEGER NOT NULL, month INTEGER NOT NULL, "
        "day INTEGER NOT NULL, weekday_mask INTEGER NOT NULL, enabled INTEGER NOT NULL, "
        "next_occurrence INTEGER NOT NULL, last_occurrence_key TEXT NOT NULL, sound_path TEXT NOT NULL, "
        "command_enabled INTEGER NOT NULL, command_target TEXT NOT NULL, command_arguments TEXT NOT NULL, "
        "command_working_directory TEXT NOT NULL, command_show_window INTEGER NOT NULL, "
        "command_error TEXT NOT NULL, creation_order INTEGER NOT NULL);"
        "CREATE TABLE IF NOT EXISTS completions("
        "id INTEGER PRIMARY KEY, item_type INTEGER NOT NULL, item_id INTEGER NOT NULL, name TEXT NOT NULL, "
        "sound_path TEXT NOT NULL, command_enabled INTEGER NOT NULL, command_target TEXT NOT NULL, "
        "command_arguments TEXT NOT NULL, command_working_directory TEXT NOT NULL, "
        "command_show_window INTEGER NOT NULL, command_processed INTEGER NOT NULL, created_at INTEGER NOT NULL);"
        "PRAGMA user_version=1;");
}

void Repository::initializeSettingsDatabase() const {
    Connection database{settingsPath_};
    database.execute("PRAGMA journal_mode=WAL;");
    database.execute("CREATE TABLE IF NOT EXISTS settings(key TEXT PRIMARY KEY, value TEXT NOT NULL);");
}

std::vector<Timer> Repository::loadTimers() const {
    Connection database{schedulingPath_};
    Statement statement{database.get(),
                        "SELECT id,name,duration_seconds,remaining_seconds,deadline,state,sound_path,"
                        "command_enabled,command_target,command_arguments,command_working_directory,"
                        "command_show_window,command_error,creation_order FROM timers ORDER BY creation_order;"};
    std::vector<Timer> timers;
    while (statement.next()) {
        Timer timer;
        timer.id = statement.integer64(0);
        timer.name = statement.text(1);
        timer.durationSeconds = statement.integer64(2);
        timer.remainingSeconds = statement.integer64(3);
        timer.deadline = statement.integer64(4);
        timer.state = static_cast<TimerState>(statement.integer(5));
        timer.soundPath = statement.text(6);
        timer.command = readCommand(statement, 7);
        timer.commandError = statement.text(12);
        timer.creationOrder = statement.integer64(13);
        timers.push_back(std::move(timer));
    }
    return timers;
}

std::vector<Alarm> Repository::loadAlarms() const {
    Connection database{schedulingPath_};
    Statement statement{database.get(),
                        "SELECT id,name,hour,minute,second,mode,year,month,day,weekday_mask,enabled,"
                        "next_occurrence,last_occurrence_key,sound_path,command_enabled,command_target,"
                        "command_arguments,command_working_directory,command_show_window,command_error,"
                        "creation_order FROM alarms ORDER BY creation_order;"};
    std::vector<Alarm> alarms;
    while (statement.next()) {
        Alarm alarm;
        alarm.id = statement.integer64(0);
        alarm.name = statement.text(1);
        alarm.hour = statement.integer(2);
        alarm.minute = statement.integer(3);
        alarm.second = statement.integer(4);
        alarm.mode = static_cast<AlarmMode>(statement.integer(5));
        alarm.year = statement.integer(6);
        alarm.month = statement.integer(7);
        alarm.day = statement.integer(8);
        alarm.weekdayMask = static_cast<unsigned>(statement.integer(9));
        alarm.isEnabled = statement.integer(10) != 0;
        alarm.nextOccurrence = statement.integer64(11);
        alarm.lastOccurrenceKey = statement.text(12);
        alarm.soundPath = statement.text(13);
        alarm.command = readCommand(statement, 14);
        alarm.commandError = statement.text(19);
        alarm.creationOrder = statement.integer64(20);
        alarms.push_back(std::move(alarm));
    }
    return alarms;
}

std::vector<Completion> Repository::loadCompletions() const {
    Connection database{schedulingPath_};
    Statement statement{database.get(),
                        "SELECT id,item_type,item_id,name,sound_path,command_enabled,command_target,"
                        "command_arguments,command_working_directory,command_show_window,command_processed,"
                        "created_at FROM completions ORDER BY created_at,id;"};
    std::vector<Completion> completions;
    while (statement.next()) {
        Completion completion;
        completion.id = statement.integer64(0);
        completion.itemType = static_cast<ItemType>(statement.integer(1));
        completion.itemId = statement.integer64(2);
        completion.name = statement.text(3);
        completion.soundPath = statement.text(4);
        completion.command = readCommand(statement, 5);
        completion.isCommandProcessed = statement.integer(10) != 0;
        completion.createdAt = statement.integer64(11);
        completions.push_back(std::move(completion));
    }
    return completions;
}

std::int64_t Repository::saveTimer(Timer& timer) const {
    Connection database{schedulingPath_};
    Statement statement{database.get(),
                        "INSERT INTO timers(id,name,duration_seconds,remaining_seconds,deadline,state,sound_path,"
                        "command_enabled,command_target,command_arguments,command_working_directory,"
                        "command_show_window,command_error,creation_order) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?) "
                        "ON CONFLICT(id) DO UPDATE SET name=excluded.name,duration_seconds=excluded.duration_seconds,"
                        "remaining_seconds=excluded.remaining_seconds,deadline=excluded.deadline,state=excluded.state,"
                        "sound_path=excluded.sound_path,command_enabled=excluded.command_enabled,"
                        "command_target=excluded.command_target,command_arguments=excluded.command_arguments,"
                        "command_working_directory=excluded.command_working_directory,"
                        "command_show_window=excluded.command_show_window,command_error=excluded.command_error,"
                        "creation_order=excluded.creation_order;"};
    if (timer.id == 0) {
        timer.id = nextCreationOrder() + 1'000'000;
    }
    statement.bind(1, timer.id);
    statement.bind(2, timer.name);
    statement.bind(3, timer.durationSeconds);
    statement.bind(4, timer.remainingSeconds);
    statement.bind(5, timer.deadline);
    statement.bind(6, static_cast<int>(timer.state));
    statement.bind(7, timer.soundPath);
    bindCommand(statement, 8, timer.command);
    statement.bind(13, timer.commandError);
    statement.bind(14, timer.creationOrder);
    statement.finish();
    return timer.id;
}

std::int64_t Repository::saveAlarm(Alarm& alarm) const {
    Connection database{schedulingPath_};
    Statement statement{database.get(),
                        "INSERT INTO alarms(id,name,hour,minute,second,mode,year,month,day,weekday_mask,enabled,"
                        "next_occurrence,last_occurrence_key,sound_path,command_enabled,command_target,"
                        "command_arguments,command_working_directory,command_show_window,command_error,creation_order) "
                        "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?) ON CONFLICT(id) DO UPDATE SET "
                        "name=excluded.name,hour=excluded.hour,minute=excluded.minute,second=excluded.second,"
                        "mode=excluded.mode,year=excluded.year,month=excluded.month,day=excluded.day,"
                        "weekday_mask=excluded.weekday_mask,enabled=excluded.enabled,"
                        "next_occurrence=excluded.next_occurrence,last_occurrence_key=excluded.last_occurrence_key,"
                        "sound_path=excluded.sound_path,command_enabled=excluded.command_enabled,"
                        "command_target=excluded.command_target,command_arguments=excluded.command_arguments,"
                        "command_working_directory=excluded.command_working_directory,"
                        "command_show_window=excluded.command_show_window,command_error=excluded.command_error,"
                        "creation_order=excluded.creation_order;"};
    if (alarm.id == 0) {
        alarm.id = nextCreationOrder() + 2'000'000;
    }
    statement.bind(1, alarm.id);
    statement.bind(2, alarm.name);
    statement.bind(3, alarm.hour);
    statement.bind(4, alarm.minute);
    statement.bind(5, alarm.second);
    statement.bind(6, static_cast<int>(alarm.mode));
    statement.bind(7, alarm.year);
    statement.bind(8, alarm.month);
    statement.bind(9, alarm.day);
    statement.bind(10, static_cast<int>(alarm.weekdayMask));
    statement.bind(11, alarm.isEnabled);
    statement.bind(12, alarm.nextOccurrence);
    statement.bind(13, alarm.lastOccurrenceKey);
    statement.bind(14, alarm.soundPath);
    bindCommand(statement, 15, alarm.command);
    statement.bind(20, alarm.commandError);
    statement.bind(21, alarm.creationOrder);
    statement.finish();
    return alarm.id;
}

std::int64_t Repository::saveCompletion(Completion& completion) const {
    Connection database{schedulingPath_};
    Statement statement{database.get(),
                        "INSERT INTO completions(id,item_type,item_id,name,sound_path,command_enabled,command_target,"
                        "command_arguments,command_working_directory,command_show_window,command_processed,created_at) "
                        "VALUES(?,?,?,?,?,?,?,?,?,?,?,?) ON CONFLICT(id) DO UPDATE SET command_processed=excluded.command_processed;"};
    if (completion.id == 0) {
        Statement maximum{database.get(), "SELECT COALESCE(MAX(id),0)+1 FROM completions;"};
        completion.id = maximum.next() ? maximum.integer64(0) : 1;
    }
    statement.bind(1, completion.id);
    statement.bind(2, static_cast<int>(completion.itemType));
    statement.bind(3, completion.itemId);
    statement.bind(4, completion.name);
    statement.bind(5, completion.soundPath);
    bindCommand(statement, 6, completion.command);
    statement.bind(11, completion.isCommandProcessed);
    statement.bind(12, completion.createdAt);
    statement.finish();
    return completion.id;
}

void Repository::deleteTimer(std::int64_t id) const {
    Connection database{schedulingPath_};
    Statement statement{database.get(), "DELETE FROM timers WHERE id=?;"};
    statement.bind(1, id);
    statement.finish();
}

void Repository::deleteAlarm(std::int64_t id) const {
    Connection database{schedulingPath_};
    Statement statement{database.get(), "DELETE FROM alarms WHERE id=?;"};
    statement.bind(1, id);
    statement.finish();
}

void Repository::deleteCompletion(std::int64_t id) const {
    Connection database{schedulingPath_};
    Statement statement{database.get(), "DELETE FROM completions WHERE id=?;"};
    statement.bind(1, id);
    statement.finish();
}

void Repository::clearSchedulingData() const {
    Connection database{schedulingPath_};
    database.execute("BEGIN IMMEDIATE; DELETE FROM completions; DELETE FROM timers; DELETE FROM alarms; COMMIT;");
}

std::int64_t Repository::nextCreationOrder() const {
    Connection database{schedulingPath_};
    Statement statement{database.get(),
                        "SELECT MAX(value) FROM (SELECT COALESCE(MAX(creation_order),0) AS value FROM timers "
                        "UNION ALL SELECT COALESCE(MAX(creation_order),0) FROM alarms);"};
    return statement.next() ? statement.integer64(0) + 1 : 1;
}

std::string Repository::setting(const std::string& key, const std::string& fallback) const {
    Connection database{settingsPath_};
    Statement statement{database.get(), "SELECT value FROM settings WHERE key=?;"};
    statement.bind(1, key);
    return statement.next() ? statement.text(0) : fallback;
}

void Repository::setSetting(const std::string& key, const std::string& value) const {
    Connection database{settingsPath_};
    Statement statement{database.get(),
                        "INSERT INTO settings(key,value) VALUES(?,?) "
                        "ON CONFLICT(key) DO UPDATE SET value=excluded.value;"};
    statement.bind(1, key);
    statement.bind(2, value);
    statement.finish();
}

const std::filesystem::path& Repository::applicationDirectory() const {
    return applicationDirectory_;
}

} // namespace timer_tool
