#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>

#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Widget.H>
#include <FL/fl_draw.H>

#include <sqlite3.h>

#include <filesystem>
#include <cstdint>
#include <ctime>
#include <iterator>
#include <sstream>
#include <string>

namespace {

constexpr wchar_t kApplicationName[] = L"System Tray App Template";
constexpr wchar_t kApplicationId[] = L"SystemTrayAppTemplate";
constexpr UINT kTrayMessage = WM_APP + 42;
constexpr UINT kTrayOpen = 1;
constexpr UINT kTrayExit = 2;

const Fl_Color kBackground = fl_rgb_color(16, 23, 34);
const Fl_Color kPanel = fl_rgb_color(24, 35, 48);
const Fl_Color kPanelHover = fl_rgb_color(34, 49, 65);
const Fl_Color kText = fl_rgb_color(232, 240, 248);
const Fl_Color kMuted = fl_rgb_color(129, 149, 170);
const Fl_Color kBorder = fl_rgb_color(49, 64, 83);
const Fl_Color kGreen = fl_rgb_color(40, 174, 154);

std::string now_text() {
    const auto now = std::time(nullptr);
    std::tm local{}; localtime_s(&local, &now);
    char text[32]{}; std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", &local);
    return text;
}

bool set_auto_start_registry(bool enabled) {
    constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    HKEY key = nullptr;
    if (enabled) {
        if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) return false;
        std::wstring executable(32768, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
        if (length == 0 || length >= executable.size()) { RegCloseKey(key); return false; }
        executable.resize(length);
        const std::wstring command = L"\"" + executable + L"\"";
        const LONG result = RegSetValueExW(key, kApplicationId, 0, REG_SZ,
            reinterpret_cast<const BYTE*>(command.c_str()), static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(key); return result == ERROR_SUCCESS;
    }
    const LONG open_result = RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key);
    if (open_result == ERROR_FILE_NOT_FOUND) return true;
    if (open_result != ERROR_SUCCESS) return false;
    const LONG result = RegDeleteValueW(key, kApplicationId);
    RegCloseKey(key); return result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND;
}

bool auto_start_registry_enabled() {
    constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return false;
    DWORD type = 0;
    const LONG result = RegQueryValueExW(key, kApplicationId, nullptr, &type, nullptr, nullptr);
    RegCloseKey(key); return result == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ);
}

class Database {
public:
    Database() {
        PWSTR raw_path = nullptr;
        SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &raw_path);
        std::filesystem::path folder(raw_path ? raw_path : L".");
        if (raw_path) CoTaskMemFree(raw_path);
        folder /= kApplicationId;
        std::filesystem::create_directories(folder);
        path_ = folder / L"app.db";
        initialize();
    }

    int item_count() const { return scalar("SELECT COUNT(*) FROM app_items;"); }
    std::uintmax_t size() const { std::error_code error; return std::filesystem::file_size(path_, error); }
    bool auto_start() const { return auto_start_registry_enabled(); }
    bool set_auto_start(bool enabled) const {
        if (!set_auto_start_registry(enabled)) return false;
        sqlite3* db = open(); if (!db) return false;
        sqlite3_stmt* stmt = prepare(db, "UPDATE settings SET value=? WHERE key='auto_start';");
        bind(stmt, 1, enabled ? "1" : "0"); step_done(stmt); finalize(stmt); sqlite3_close(db); return true;
    }
    void reset_data() const {
        sqlite3* db = open(); if (!db) return;
        execute(db, "DELETE FROM app_items;"); sqlite3_close(db);
    }

private:
    std::filesystem::path path_;

    sqlite3* open() const {
        sqlite3* db = nullptr;
        if (sqlite3_open_v2(path_.string().c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr) != SQLITE_OK) {
            if (db) sqlite3_close(db); return nullptr;
        }
        sqlite3_busy_timeout(db, 3000); return db;
    }
    void initialize() const {
        sqlite3* db = open(); if (!db) return;
        execute(db, "PRAGMA journal_mode=WAL;");
        execute(db,
            "CREATE TABLE IF NOT EXISTS settings (key TEXT PRIMARY KEY, value TEXT NOT NULL);"
            "CREATE TABLE IF NOT EXISTS app_items (id INTEGER PRIMARY KEY, label TEXT NOT NULL, created_at TEXT NOT NULL);");
        execute(db, "INSERT OR IGNORE INTO settings(key,value) VALUES('auto_start','0');");
        sqlite3_close(db);
    }
    int scalar(const char* sql) const {
        sqlite3* db = open(); if (!db) return 0;
        sqlite3_stmt* stmt = prepare(db, sql); int result = 0;
        if (stmt && sqlite3_step(stmt) == SQLITE_ROW) result = sqlite3_column_int(stmt, 0);
        finalize(stmt); sqlite3_close(db); return result;
    }
    static sqlite3_stmt* prepare(sqlite3* db, const char* sql) { sqlite3_stmt* stmt = nullptr; sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr); return stmt; }
    static void execute(sqlite3* db, const char* sql) { char* error = nullptr; sqlite3_exec(db, sql, nullptr, nullptr, &error); sqlite3_free(error); }
    static void bind(sqlite3_stmt* stmt, int index, const std::string& value) { if (stmt) sqlite3_bind_text(stmt, index, value.c_str(), -1, SQLITE_TRANSIENT); }
    static void step_done(sqlite3_stmt* stmt) { if (stmt) sqlite3_step(stmt); }
    static void finalize(sqlite3_stmt* stmt) { if (stmt) sqlite3_finalize(stmt); }
};

class SettingsCheckButton : public Fl_Check_Button {
public:
    SettingsCheckButton(int x, int y, int w, int h, const char* label) : Fl_Check_Button(x, y, w, h, label) { box(FL_NO_BOX); labelsize(12); }
protected:
    void draw() override {
        const bool checked = value() != 0;
        constexpr int side = 18;
        const int top = y() + (h() - side) / 2;
        fl_color(checked ? kGreen : kPanel); fl_rounded_rectf(x(), top, side, side, 5);
        fl_color(checked ? kGreen : kBorder); fl_rounded_rect(x(), top, side, side, 5);
        if (checked) {
            fl_color(kText); fl_line_style(FL_SOLID, 2);
            fl_line(x() + 4, top + 9, x() + 8, top + 13); fl_line(x() + 8, top + 13, x() + 15, top + 5);
            fl_line_style(FL_SOLID, 0);
        }
        fl_color(checked ? kText : kMuted); fl_font(labelfont(), labelsize());
        fl_draw(label(), x() + side + 9, y(), w() - side - 9, h(), FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
        if (Fl::focus() == this) draw_focus();
    }
};

class App;
App* g_app = nullptr;
void show_app();
void exit_app();

LRESULT CALLBACK tray_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == kTrayMessage) {
        if (lparam == WM_LBUTTONUP) { show_app(); return 0; }
        if (lparam == WM_RBUTTONUP || lparam == WM_CONTEXTMENU) {
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, kTrayOpen, L"Open"); AppendMenuW(menu, MF_STRING, kTrayExit, L"Exit");
            POINT point{}; GetCursorPos(&point); SetForegroundWindow(hwnd);
            const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, hwnd, nullptr);
            DestroyMenu(menu); if (command == kTrayOpen) show_app(); else if (command == kTrayExit) exit_app(); return 0;
        }
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

class TrayIcon {
public:
    void create() {
        const HINSTANCE instance = GetModuleHandleW(nullptr);
        WNDCLASSW klass{}; klass.lpfnWndProc = tray_proc; klass.hInstance = instance; klass.lpszClassName = L"SystemTrayAppTemplateTray";
        RegisterClassW(&klass);
        hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, klass.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, nullptr);
        using LoadIconMetricFn = HRESULT (WINAPI*)(HINSTANCE, PCWSTR, int, HICON*);
        const auto load_icon_metric = reinterpret_cast<LoadIconMetricFn>(GetProcAddress(GetModuleHandleW(L"comctl32.dll"), "LoadIconMetric"));
        if (!load_icon_metric || FAILED(load_icon_metric(instance, MAKEINTRESOURCEW(101), LIM_SMALL, &icon_))) {
            icon_ = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(101), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
        }
        data_ = {}; data_.cbSize = sizeof(data_); data_.hWnd = hwnd_; data_.uID = 1; data_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
        data_.uCallbackMessage = kTrayMessage; data_.hIcon = icon_; lstrcpynW(data_.szTip, kApplicationName, static_cast<int>(std::size(data_.szTip)));
        Shell_NotifyIconW(NIM_ADD, &data_);
    }
    void remove() { Shell_NotifyIconW(NIM_DELETE, &data_); if (icon_) DestroyIcon(icon_); icon_ = nullptr; if (hwnd_) DestroyWindow(hwnd_); hwnd_ = nullptr; }
private:
    HWND hwnd_{}; HICON icon_{}; NOTIFYICONDATAW data_{};
};

class App {
public:
    App() { g_app = this; build_ui(); tray_.create(); refresh(); }
    ~App() { tray_.remove(); g_app = nullptr; }
    void show() { main_->show(); main_->take_focus(); refresh(); }
    void hide() { main_->hide(); }
    void quit() { tray_.remove(); main_->hide(); quitting_ = true; }
    bool running() const { return !quitting_; }

private:
    Database database_; TrayIcon tray_; bool quitting_{};
    Fl_Double_Window* main_{}; Fl_Group* dashboard_{}; Fl_Group* settings_{};
    Fl_Box* item_count_{}; Fl_Box* status_{}; Fl_Box* database_summary_{}; SettingsCheckButton* auto_start_{};

    static void show_settings_cb(Fl_Widget*, void* data) { static_cast<App*>(data)->show_settings(); }
    static void show_dashboard_cb(Fl_Widget*, void* data) { static_cast<App*>(data)->show_dashboard(); }
    static void hide_cb(Fl_Widget*, void* data) { static_cast<App*>(data)->hide(); }
    static void reset_cb(Fl_Widget*, void* data) { auto* app = static_cast<App*>(data); app->database_.reset_data(); app->refresh(); }
    static void auto_start_cb(Fl_Widget*, void* data) {
        auto* app = static_cast<App*>(data); const bool enabled = app->auto_start_->value() != 0;
        if (!app->database_.set_auto_start(enabled)) app->auto_start_->value(!enabled);
        app->auto_start_->redraw();
    }

    void build_ui() {
        Fl::background(16, 23, 34); Fl::foreground(232, 240, 248);
        main_ = new Fl_Double_Window(430, 390, "System Tray App Template");
        main_->color(kBackground); main_->callback([](Fl_Widget* window, void*) { window->hide(); });

        dashboard_ = new Fl_Group(0, 0, 430, 390);
        add_label(26, 26, 378, 26, "SYSTEM TRAY APP TEMPLATE", kText, 17, FL_BOLD);
        add_label(26, 56, 378, 20, "A clean foundation for your Windows tray utility.", kMuted, 11);
        auto* card = new Fl_Box(26, 98, 378, 112); card->box(FL_FLAT_BOX); card->color(kPanel);
        item_count_ = add_label(46, 119, 330, 26, "0 application records", kText, 17, FL_BOLD);
        status_ = add_label(46, 151, 330, 18, "Add your application behavior and data model here.", kMuted, 11);
        auto* settings_button = new Fl_Button(26, 296, 182, 38, "Settings"); style_button(settings_button); settings_button->callback(show_settings_cb, this);
        auto* hide_button = new Fl_Button(222, 296, 182, 38, "Hide to tray"); style_button(hide_button); hide_button->callback(hide_cb, this);
        dashboard_->end();

        settings_ = new Fl_Group(0, 0, 430, 390); settings_->hide();
        add_label(26, 26, 378, 26, "SETTINGS", kText, 17, FL_BOLD);
        add_label(26, 62, 378, 18, "DATABASE SUMMARY", kMuted, 10, FL_BOLD);
        database_summary_ = add_label(26, 84, 378, 34, "", kText, 12);
        auto_start_ = new SettingsCheckButton(26, 138, 260, 30, "Auto start on boot"); auto_start_->callback(auto_start_cb, this);
        auto* reset_button = new Fl_Button(26, 212, 378, 38, "Reset application data"); style_button(reset_button); reset_button->color(fl_rgb_color(122, 41, 50)); reset_button->callback(reset_cb, this);
        auto* back_button = new Fl_Button(26, 296, 378, 38, "Back"); style_button(back_button); back_button->callback(show_dashboard_cb, this);
        settings_->end();
        main_->end();
    }

    Fl_Box* add_label(int x, int y, int w, int h, const char* text, Fl_Color color, int size, Fl_Font font = FL_HELVETICA) {
        auto* label = new Fl_Box(x, y, w, h, text); label->box(FL_NO_BOX); label->labelcolor(color); label->labelsize(size); label->labelfont(font); label->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE); return label;
    }
    void style_button(Fl_Button* button) { button->box(FL_FLAT_BOX); button->color(kPanel); button->selection_color(kPanelHover); button->labelcolor(kText); button->labelsize(12); }
    void refresh() {
        const int count = database_.item_count(); item_count_->copy_label((std::to_string(count) + " application record" + (count == 1 ? "" : "s")).c_str());
        std::ostringstream text; text << "Database: " << count << " records  ·  " << (database_.size() / 1024) << " KB";
        database_summary_->copy_label(text.str().c_str()); auto_start_->value(database_.auto_start()); auto_start_->redraw();
    }
    void show_settings() { dashboard_->hide(); settings_->show(); refresh(); }
    void show_dashboard() { settings_->hide(); dashboard_->show(); refresh(); }
};

void show_app() { if (g_app) g_app->show(); }
void exit_app() { if (g_app) g_app->quit(); }

} // namespace

int main() {
    App app; app.show();
    while (app.running() && Fl::wait()) {}
    return 0;
}
