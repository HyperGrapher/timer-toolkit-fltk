#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Browser.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Native_File_Chooser.H>
#include <FL/Fl_Scroll.H>
#include <FL/Fl_Spinner.H>
#include <FL/Fl_Value_Slider.H>
#include <FL/Fl_Widget.H>
#include <FL/fl_ask.H>
#include <FL/fl_draw.H>
#include <FL/platform.H>

#include "audio_player.hpp"
#include "command_launcher.hpp"
#include "domain.hpp"
#include "repository.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace timer_tool {
namespace {

constexpr wchar_t kApplicationName[] = L"TimerTool";
constexpr wchar_t kApplicationId[] = L"TimerTool";
constexpr wchar_t kTrayWindowClass[] = L"TimerTool.TrayWindow";
constexpr wchar_t kSingleInstanceName[] = L"Local\\TimerTool.SingleInstance";
constexpr UINT kTrayMessage = WM_APP + 42;
constexpr UINT kShowApplicationMessage = WM_APP + 43;
constexpr UINT kTrayOpen = 1;
constexpr UINT kTraySilence = 2;
constexpr UINT kTrayExit = 3;

constexpr int kWindowWidth = 460;
constexpr int kWindowHeight = 620;
constexpr int kHeaderHeight = 54;
constexpr int kNavigationHeight = 60;
constexpr int kContentBottom = kWindowHeight - kNavigationHeight;

constexpr Fl_Font kDisplayFont = FL_FREE_FONT;
constexpr Fl_Font kDisplayBoldFont = FL_FREE_FONT + 1;
constexpr Fl_Font kInterfaceFont = FL_FREE_FONT + 2;
constexpr Fl_Font kInterfaceBoldFont = FL_FREE_FONT + 3;

const Fl_Color kBackground = fl_rgb_color(21, 23, 19);
const Fl_Color kPanel = fl_rgb_color(32, 35, 30);
const Fl_Color kPanelHover = fl_rgb_color(48, 52, 45);
const Fl_Color kText = fl_rgb_color(241, 238, 230);
const Fl_Color kMuted = fl_rgb_color(162, 169, 159);
const Fl_Color kRule = fl_rgb_color(68, 74, 66);
const Fl_Color kAccent = fl_rgb_color(45, 111, 168);
const Fl_Color kPaused = fl_rgb_color(217, 154, 43);
const Fl_Color kCompleted = fl_rgb_color(132, 141, 133);
const Fl_Color kDanger = fl_rgb_color(225, 95, 84);
const Fl_Color kWarningBackground = fl_rgb_color(61, 33, 31);
const Fl_Color kInputBackground = fl_rgb_color(16, 18, 15);
const Fl_Color kInputText = kText;
const Fl_Color kCompletionBackground = fl_rgb_color(8, 9, 7);
const Fl_Color kCompletionText = fl_rgb_color(246, 240, 228);
const Fl_Color kCompletionMuted = fl_rgb_color(177, 181, 172);
const Fl_Color kCompletionSignal = fl_rgb_color(224, 82, 45);

class App;
App* gApplication = nullptr;

std::string trim(std::string value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::filesystem::path defaultSoundPath() {
    wchar_t windowsDirectory[MAX_PATH]{};
    if (GetWindowsDirectoryW(windowsDirectory, MAX_PATH) == 0) {
        return {};
    }
    const auto mediaDirectory = std::filesystem::path{windowsDirectory} / L"Media";
    const auto alarm = mediaDirectory / L"Alarm01.wav";
    if (std::filesystem::exists(alarm)) {
        return alarm;
    }
    const auto calendar = mediaDirectory / L"Windows Notify Calendar.wav";
    return std::filesystem::exists(calendar) ? calendar : std::filesystem::path{};
}

bool setAutoStart(bool enabled) {
    constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    HKEY key = nullptr;
    if (!enabled) {
        const auto opened = RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key);
        if (opened == ERROR_FILE_NOT_FOUND) {
            return true;
        }
        if (opened != ERROR_SUCCESS) {
            return false;
        }
        const auto result = RegDeleteValueW(key, kApplicationId);
        RegCloseKey(key);
        return result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND;
    }

    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS) {
        return false;
    }
    std::wstring executable(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
    if (length == 0 || length >= executable.size()) {
        RegCloseKey(key);
        return false;
    }
    executable.resize(length);
    const std::wstring command = L"\"" + executable + L"\" --autostart";
    const auto result = RegSetValueExW(key, kApplicationId, 0, REG_SZ,
                                       reinterpret_cast<const BYTE*>(command.c_str()),
                                       static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return result == ERROR_SUCCESS;
}

bool isAutoStartEnabled() {
    constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    const auto result = RegQueryValueExW(key, kApplicationId, nullptr, &type, nullptr, nullptr);
    RegCloseKey(key);
    return result == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ);
}

void styleButton(Fl_Button* button, Fl_Color color = kPanel) {
    button->box(FL_BORDER_BOX);
    if (color == kDanger) {
        button->color(kPanel);
        button->selection_color(kWarningBackground);
        button->labelcolor(kDanger);
    } else {
        button->color(color);
        button->selection_color(color == kAccent ? fl_darker(kAccent) : kPanelHover);
        button->labelcolor(color == kAccent ? FL_WHITE : kText);
    }
    button->labelfont(kInterfaceFont);
    button->labelsize(12);
}

void styleCardButton(Fl_Button* button) {
    styleButton(button, kPanel);
}

Fl_Box* addLabel(int x, int y, int width, int height, const std::string& text, int size = 12,
                 Fl_Color color = kText, Fl_Font font = kInterfaceFont) {
    auto* label = new Fl_Box(x, y, width, height);
    label->copy_label(text.c_str());
    label->box(FL_NO_BOX);
    label->labelcolor(color);
    label->labelsize(size);
    label->labelfont(font);
    label->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
    return label;
}

Fl_Box* addPanel(int x, int y, int width, int height) {
    auto* panel = new Fl_Box(x, y, width, height);
    panel->box(FL_BORDER_BOX);
    panel->color(kPanel);
    return panel;
}

Fl_Box* addRule(int x, int y, int width, Fl_Color color = kRule) {
    auto* rule = new Fl_Box(x, y, width, 1);
    rule->box(FL_FLAT_BOX);
    rule->color(color);
    return rule;
}

void styleFormControls(Fl_Group& group) {
    for (int index = 0; index < group.children(); ++index) {
        auto* widget = group.child(index);
        if (auto* input = dynamic_cast<Fl_Input*>(widget)) {
            input->color(kInputBackground);
            input->textcolor(kInputText);
            input->cursor_color(kInputText);
            input->selection_color(kAccent);
            input->textsize(13);
            input->textfont(kInterfaceFont);
        }
        if (auto* spinner = dynamic_cast<Fl_Spinner*>(widget)) {
            spinner->color(kInputBackground);
            spinner->textcolor(kInputText);
            spinner->selection_color(kAccent);
            spinner->textfont(kInterfaceFont);
        }
        if (auto* choice = dynamic_cast<Fl_Choice*>(widget)) {
            choice->color(kInputBackground);
            choice->textcolor(kInputText);
            choice->selection_color(kAccent);
            choice->textsize(13);
            choice->textfont(kInterfaceFont);
        }
        if (auto* childGroup = dynamic_cast<Fl_Group*>(widget)) {
            styleFormControls(*childGroup);
        }
    }
}

class TimeSpinner final : public Fl_Spinner {
public:
    TimeSpinner(int x, int y, int width, int height) : Fl_Spinner(x, y, width, height) {
        step(1);
        textsize(13);
    }

    int handle(int event) override {
        if (event == FL_PASTE) {
            return 1;
        }
        if (event == FL_KEYDOWN) {
            const bool isPaste = (Fl::event_state(FL_CTRL) && (Fl::event_key() == 'v' || Fl::event_key() == 'V')) ||
                                 (Fl::event_state(FL_SHIFT) && Fl::event_key() == FL_Insert);
            if (isPaste) {
                return 1;
            }
        }
        return Fl_Spinner::handle(event);
    }
};

class CountdownRail final : public Fl_Widget {
public:
    CountdownRail(int x, int y, int width, int height, std::int64_t durationSeconds,
                  std::int64_t remainingSeconds, TimerState state)
        : Fl_Widget(x, y, width, height), durationSeconds_(std::max<std::int64_t>(1, durationSeconds)),
          remainingSeconds_(std::max<std::int64_t>(0, remainingSeconds)), state_(state) {}

    void update(std::int64_t remainingSeconds, TimerState state) {
        remainingSeconds_ = std::max<std::int64_t>(0, remainingSeconds);
        state_ = state;
        redraw();
    }

private:
    std::int64_t durationSeconds_;
    std::int64_t remainingSeconds_;
    TimerState state_;

    void draw() override {
        const int railY = y() + h() / 2;
        fl_color(kRule);
        fl_rectf(x(), railY, w(), 2);

        if (state_ == TimerState::completed) {
            fl_color(kCompleted);
            fl_rectf(x(), railY - 2, 6, 6);
            return;
        }

        const Fl_Color stateColor = state_ == TimerState::paused ? kPaused : kAccent;
        if (remainingSeconds_ <= 60) {
            constexpr int kTickCount = 12;
            constexpr int kGap = 4;
            const int tickWidth = std::max(2, (w() - (kTickCount - 1) * kGap) / kTickCount);
            const int activeTicks = static_cast<int>((remainingSeconds_ + 4) / 5);
            for (int index = 0; index < kTickCount; ++index) {
                fl_color(index < activeTicks ? stateColor : kRule);
                const int tickX = x() + index * (tickWidth + kGap);
                fl_rectf(tickX, railY - 2, tickWidth, index < activeTicks ? 6 : 3);
            }
            return;
        }

        const int remainingWidth = std::clamp(
            static_cast<int>((remainingSeconds_ * static_cast<std::int64_t>(w())) / durationSeconds_), 0, w());
        fl_color(stateColor);
        if (state_ == TimerState::paused) {
            for (int offset = 0; offset < remainingWidth; offset += 10) {
                fl_rectf(x() + offset, railY - 1, std::min(6, remainingWidth - offset), 4);
            }
            return;
        }
        fl_rectf(x(), railY - 1, remainingWidth, 4);
    }
};

class MainWindow final : public Fl_Double_Window {
public:
    MainWindow(App& application) : Fl_Double_Window(kWindowWidth, kWindowHeight), application_(application) {}
    int handle(int event) override;

private:
    App& application_;
    bool isDragging_{};
    int dragOffsetX_{};
    int dragOffsetY_{};
};

enum class ActionKind {
    pauseTimer,
    restartTimer,
    editTimer,
    deleteTimer,
    toggleAlarm,
    editAlarm,
    deleteAlarm,
};

struct ItemAction {
    App* application{};
    ActionKind kind{};
    std::int64_t id{};
};

struct TimerCardView {
    std::int64_t id{};
    Fl_Box* remainingTime{};
    CountdownRail* progress{};
};

struct AlarmCardView {
    std::int64_t id{};
    Fl_Box* nextOccurrence{};
};

LRESULT CALLBACK trayWindowProcedure(HWND window, UINT message, WPARAM wordParameter, LPARAM longParameter);

class TrayIcon {
public:
    bool create();
    void remove();
    [[nodiscard]] HWND window() const { return window_; }

private:
    HWND window_{};
    HICON icon_{};
    NOTIFYICONDATAW notification_{};
};

class App {
public:
    explicit App(bool isAutoStartLaunch)
        : timers_(repository_.loadTimers()), alarms_(repository_.loadAlarms()),
          completions_(repository_.loadCompletions()) {
        gApplication = this;
        initializeSettings();
        buildUi();
        if (!tray_.create()) {
            throw std::runtime_error("Unable to create the TimerTool tray icon.");
        }
        recoverSchedules();
        processPendingCommands();
        refreshAll();
        Fl::add_timeout(0.1, tickCallback, this);
        if (!isAutoStartLaunch) {
            show();
        }
    }

    ~App() {
        Fl::remove_timeout(tickCallback, this);
        audio_.stop();
        tray_.remove();
        gApplication = nullptr;
    }

    App(const App&) = delete;
    App& operator=(const App&) = delete;

    [[nodiscard]] bool isRunning() const { return isRunning_; }
    [[nodiscard]] bool hasVisibleWindow() const {
        return mainWindow_->shown() || completionWindow_->shown();
    }
    [[nodiscard]] bool isDialogOpen() const { return isDialogOpen_; }
    [[nodiscard]] std::string nextEventSummary() const;

    void show();
    void hide() { mainWindow_->hide(); }
    void requestFocusCheck() { Fl::remove_timeout(focusCheckCallback, this); Fl::add_timeout(0.12, focusCheckCallback, this); }
    void silence() { audio_.stop(); isCompletionAudioActive_ = false; }
    void requestExit();
    void rescheduleAfterSystemChange();
    void recoverAfterResume() { processDueItems(currentEpochMillis()); }

private:
    Repository repository_;
    AudioPlayer audio_;
    CommandLauncher commandLauncher_;
    TrayIcon tray_;
    bool isRunning_{true};
    bool isDialogOpen_{};
    std::chrono::steady_clock::time_point ignoreFocusLossUntil_{};
    int volume_{80};
    std::string defaultSound_;
    std::vector<Timer> timers_;
    std::vector<Alarm> alarms_;
    std::vector<Completion> completions_;

    MainWindow* mainWindow_{};
    Fl_Box* tabTitle_{};
    std::array<Fl_Group*, 4> tabs_{};
    std::array<Fl_Button*, 4> navigationButtons_{};
    std::array<Fl_Box*, 4> navigationIndicators_{};
    int activeTab_{};

    Fl_Group* timerListGroup_{};
    Fl_Group* timerEditorGroup_{};
    Fl_Box* timerCount_{};
    Fl_Button* newTimerButton_{};
    Fl_Scroll* timerScroll_{};
    std::vector<std::unique_ptr<ItemAction>> timerActions_;
    std::vector<TimerCardView> timerCardViews_;
    std::int64_t editingTimerId_{};
    Fl_Input* timerName_{};
    TimeSpinner* timerHours_{};
    TimeSpinner* timerMinutes_{};
    TimeSpinner* timerSeconds_{};
    Fl_Input* timerSound_{};
    Fl_Check_Button* timerCommandEnabled_{};
    Fl_Input* timerCommandTarget_{};
    Fl_Input* timerCommandArguments_{};
    Fl_Input* timerCommandWorkingDirectory_{};
    Fl_Check_Button* timerCommandVisible_{};
    Fl_Group* timerCommandFields_{};
    Fl_Box* timerCommandHint_{};

    Fl_Group* alarmListGroup_{};
    Fl_Group* alarmEditorGroup_{};
    Fl_Box* alarmCount_{};
    Fl_Button* newAlarmButton_{};
    Fl_Scroll* alarmScroll_{};
    std::vector<std::unique_ptr<ItemAction>> alarmActions_;
    std::vector<AlarmCardView> alarmCardViews_;
    std::int64_t editingAlarmId_{};
    Fl_Input* alarmName_{};
    TimeSpinner* alarmHours_{};
    TimeSpinner* alarmMinutes_{};
    TimeSpinner* alarmSeconds_{};
    Fl_Choice* alarmMode_{};
    Fl_Group* alarmDateFields_{};
    Fl_Group* alarmWeekdayFields_{};
    TimeSpinner* alarmYear_{};
    TimeSpinner* alarmMonth_{};
    TimeSpinner* alarmDay_{};
    std::array<Fl_Check_Button*, 7> alarmWeekdays_{};
    Fl_Input* alarmSound_{};
    Fl_Check_Button* alarmCommandEnabled_{};
    Fl_Input* alarmCommandTarget_{};
    Fl_Input* alarmCommandArguments_{};
    Fl_Input* alarmCommandWorkingDirectory_{};
    Fl_Check_Button* alarmCommandVisible_{};
    Fl_Group* alarmCommandFields_{};
    Fl_Box* alarmCommandHint_{};

    Fl_Box* stopwatchDisplay_{};
    Fl_Box* stopwatchCentiseconds_{};
    Fl_Box* stopwatchState_{};
    Fl_Box* stopwatchRail_{};
    Fl_Button* stopwatchStartPause_{};
    Fl_Browser* lapList_{};
    bool isStopwatchRunning_{};
    std::chrono::steady_clock::time_point stopwatchStartedAt_{};
    std::chrono::milliseconds stopwatchAccumulated_{};
    std::chrono::milliseconds lastLapElapsed_{};
    int lapCount_{};

    Fl_Check_Button* autoStart_{};
    Fl_Value_Slider* volumeSlider_{};
    Fl_Input* defaultSoundInput_{};

    Fl_Double_Window* completionWindow_{};
    Fl_Box* completionType_{};
    Fl_Box* completionHeadline_{};
    Fl_Box* completionName_{};
    Fl_Box* completionQueue_{};
    Fl_Box* completionErrorBand_{};
    Fl_Box* completionError_{};
    std::chrono::steady_clock::time_point completionAudioStartedAt_{};
    bool isCompletionAudioActive_{};

    EpochMillis lastListRefreshSecond_{};
    bool listsNeedRebuild_{};

    static void tickCallback(void* data) {
        auto* application = static_cast<App*>(data);
        application->tick();
        if (application->isRunning_) {
            Fl::repeat_timeout(0.1, tickCallback, data);
        }
    }
    static void focusCheckCallback(void* data) { static_cast<App*>(data)->hideIfFocusWasLost(); }
    static void navigationCallback(Fl_Widget* widget, void* data);
    static void itemActionCallback(Fl_Widget*, void* data);
    static void newTimerCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->openTimerEditor(0); }
    static void newAlarmCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->openAlarmEditor(0); }
    static void saveTimerCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->saveTimerEditor(); }
    static void saveAlarmCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->saveAlarmEditor(); }
    static void alarmModeCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->updateAlarmScheduleControls(); }
    static void commandToggleCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->updateCommandControls(); }
    static void cancelTimerCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->closeTimerEditor(); }
    static void cancelAlarmCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->closeAlarmEditor(); }
    static void browseTimerSoundCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->browseSound(false); }
    static void browseAlarmSoundCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->browseSound(true); }
    static void previewTimerSoundCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->previewSound(false); }
    static void previewAlarmSoundCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->previewSound(true); }
    static void noTimerSoundCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->timerSound_->value(""); }
    static void noAlarmSoundCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->alarmSound_->value(""); }
    static void defaultTimerSoundCallback(Fl_Widget*, void* data) {
        auto* app = static_cast<App*>(data); app->audio_.stop(); app->timerSound_->value(app->defaultSound_.c_str());
    }
    static void defaultAlarmSoundCallback(Fl_Widget*, void* data) {
        auto* app = static_cast<App*>(data); app->audio_.stop(); app->alarmSound_->value(app->defaultSound_.c_str());
    }
    static void stopwatchStartCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->toggleStopwatch(); }
    static void stopwatchResetCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->resetStopwatch(); }
    static void stopwatchLapCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->addLap(); }
    static void autoStartCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->changeAutoStart(); }
    static void volumeCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->changeVolume(); }
    static void browseDefaultSoundCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->browseDefaultSound(); }
    static void noDefaultSoundCallback(Fl_Widget*, void* data) {
        auto* app = static_cast<App*>(data);
        app->defaultSound_.clear();
        app->defaultSoundInput_->value("");
        app->repository_.setSetting("default_sound", "");
        app->repository_.setSetting("default_sound_configured", "1");
    }
    static void resetDataCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->resetSchedulingData(); }
    static void exitCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->requestExit(); }
    static void silenceCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->silence(); }
    static void dismissCallback(Fl_Widget*, void* data) { static_cast<App*>(data)->dismissCompletion(); }

    void initializeSettings();
    void buildUi();
    void buildTimerTab();
    void buildAlarmTab();
    void buildStopwatchTab();
    void buildSettingsTab();
    void buildCompletionWindow();
    void selectTab(int index);
    void refreshAll();
    void rebuildTimerList();
    void rebuildAlarmList();
    void updateListCountdowns(EpochMillis now);
    void refreshSettings();
    void tick();
    void recoverSchedules();
    void processDueItems(EpochMillis now);
    void triggerCompletion(ItemType itemType, std::int64_t itemId, const std::string& name,
                           const std::string& soundPath, const CommandConfig& command);
    void processPendingCommands();
    void processCommandResults();
    void showCurrentCompletion();
    void dismissCompletion();
    void removeCompletions(ItemType itemType, std::int64_t itemId);
    void hideIfFocusWasLost();
    void centerWindow(Fl_Window& window, bool useCursorMonitor) const;

    void openTimerEditor(std::int64_t id);
    void closeTimerEditor();
    void saveTimerEditor();
    void performTimerAction(ActionKind kind, std::int64_t id);
    void openAlarmEditor(std::int64_t id);
    void closeAlarmEditor();
    void saveAlarmEditor();
    void updateAlarmScheduleControls();
    void updateCommandControls();
    void performAlarmAction(ActionKind kind, std::int64_t id);
    [[nodiscard]] CommandConfig readCommandEditor(bool isAlarm) const;
    [[nodiscard]] bool validateCommand(const CommandConfig& command);
    void browseSound(bool isAlarm);
    void previewSound(bool isAlarm);
    [[nodiscard]] std::optional<std::string> chooseSound(const std::string& currentPath);

    [[nodiscard]] std::chrono::milliseconds stopwatchElapsed() const;
    void toggleStopwatch();
    void resetStopwatch();
    void addLap();
    void updateStopwatchDisplay();
    void changeAutoStart();
    void changeVolume();
    void browseDefaultSound();
    void resetSchedulingData();
};

int MainWindow::handle(int event) {
    if (event == FL_PUSH && Fl::event_y() < kHeaderHeight && Fl::event_x() < 396 &&
        Fl::event_button() == FL_LEFT_MOUSE) {
        isDragging_ = true;
        dragOffsetX_ = Fl::event_x_root() - x();
        dragOffsetY_ = Fl::event_y_root() - y();
        return 1;
    }
    if (event == FL_DRAG && isDragging_) {
        position(Fl::event_x_root() - dragOffsetX_, Fl::event_y_root() - dragOffsetY_);
        return 1;
    }
    if (event == FL_RELEASE) {
        isDragging_ = false;
    }
    if (event == FL_UNFOCUS) {
        application_.requestFocusCheck();
    }
    if (event == FL_KEYDOWN && Fl::event_key() == FL_Escape) {
        application_.hide();
        return 1;
    }
    return Fl_Double_Window::handle(event);
}

bool TrayIcon::create() {
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = trayWindowProcedure;
    windowClass.hInstance = instance;
    windowClass.lpszClassName = kTrayWindowClass;
    RegisterClassW(&windowClass);
    window_ = CreateWindowExW(WS_EX_TOOLWINDOW, kTrayWindowClass, kApplicationName, WS_POPUP, 0, 0, 0, 0, nullptr,
                              nullptr, instance, nullptr);
    if (!window_) {
        return false;
    }

    using LoadIconMetricFunction = HRESULT(WINAPI*)(HINSTANCE, PCWSTR, int, HICON*);
    const auto loadIconMetric = reinterpret_cast<LoadIconMetricFunction>(
        GetProcAddress(GetModuleHandleW(L"comctl32.dll"), "LoadIconMetric"));
    if (!loadIconMetric || FAILED(loadIconMetric(instance, MAKEINTRESOURCEW(101), LIM_SMALL, &icon_))) {
        icon_ = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(101), IMAGE_ICON,
                                             GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
                                             LR_DEFAULTCOLOR));
    }

    notification_ = {};
    notification_.cbSize = sizeof(notification_);
    notification_.hWnd = window_;
    notification_.uID = 1;
    notification_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    notification_.uCallbackMessage = kTrayMessage;
    notification_.hIcon = icon_;
    lstrcpynW(notification_.szTip, kApplicationName, static_cast<int>(std::size(notification_.szTip)));
    return Shell_NotifyIconW(NIM_ADD, &notification_) == TRUE;
}

void TrayIcon::remove() {
    if (window_) {
        Shell_NotifyIconW(NIM_DELETE, &notification_);
    }
    if (icon_) {
        DestroyIcon(icon_);
        icon_ = nullptr;
    }
    if (window_) {
        DestroyWindow(window_);
        window_ = nullptr;
    }
}

void App::initializeSettings() {
    try {
        volume_ = std::clamp(std::stoi(repository_.setting("volume", "80")), 0, 100);
    } catch (const std::exception&) {
        volume_ = 80;
        repository_.setSetting("volume", "80");
    }
    const bool isDefaultSoundConfigured = repository_.setting("default_sound_configured", "0") == "1";
    defaultSound_ = repository_.setting("default_sound", "");
    if (!isDefaultSoundConfigured) {
        defaultSound_ = defaultSoundPath().string();
        repository_.setSetting("default_sound", defaultSound_);
        repository_.setSetting("default_sound_configured", "1");
    }
    audio_.setVolume(volume_);
}

void App::buildUi() {
    Fl::set_font(kDisplayFont, "Bahnschrift SemiCondensed");
    Fl::set_font(kDisplayBoldFont, "Bahnschrift SemiBold SemiConden");
    Fl::set_font(kInterfaceFont, "Segoe UI");
    Fl::set_font(kInterfaceBoldFont, "Segoe UI Semibold");
    Fl::scheme("gtk+");
    Fl::background(21, 23, 19);
    Fl::foreground(241, 238, 230);
    Fl::visible_focus(1);
    mainWindow_ = new MainWindow(*this);
    mainWindow_->label("TimerTool");
    mainWindow_->border(0);
    mainWindow_->color(kBackground);
    mainWindow_->callback([](Fl_Widget*, void* data) { static_cast<App*>(data)->hide(); }, this);

    auto* header = new Fl_Box(0, 0, kWindowWidth, kHeaderHeight);
    header->box(FL_FLAT_BOX);
    header->color(kPanel);
    auto* applicationName = addLabel(18, 0, 102, kHeaderHeight, "TIMERTOOL", 10, kMuted, kInterfaceBoldFont);
    applicationName->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    tabTitle_ = addLabel(124, 0, 212, kHeaderHeight, "Timer", 18, kText, kInterfaceBoldFont);
    tabTitle_->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE);
    auto* hideButton = new Fl_Button(404, 10, 38, 34, "\xE2\x80\x94");
    styleButton(hideButton, kPanel);
    hideButton->tooltip("Hide to tray");
    hideButton->callback([](Fl_Widget*, void* data) { static_cast<App*>(data)->hide(); }, this);

    buildTimerTab();
    buildAlarmTab();
    buildStopwatchTab();
    buildSettingsTab();

    constexpr std::array<const char*, 4> labels{"Timer", "Alarm", "Stopwatch", "Settings"};
    for (int index = 0; index < 4; ++index) {
        auto* button = new Fl_Button(index * 115, kContentBottom, 115, kNavigationHeight, labels[index]);
        styleButton(button);
        button->box(FL_FLAT_BOX);
        button->labelsize(11);
        button->clear_visible_focus();
        button->callback(navigationCallback, this);
        navigationButtons_[index] = button;
        auto* indicator = new Fl_Box(index * 115 + 28, kContentBottom, 59, 3);
        indicator->box(FL_FLAT_BOX);
        indicator->color(kText);
        indicator->hide();
        navigationIndicators_[index] = indicator;
    }
    mainWindow_->end();
    styleFormControls(*mainWindow_);
    mainWindow_->resizable(nullptr);
    buildCompletionWindow();
    updateAlarmScheduleControls();
    updateCommandControls();
    selectTab(0);
}

void App::buildTimerTab() {
    tabs_[0] = new Fl_Group(0, kHeaderHeight, kWindowWidth, kContentBottom - kHeaderHeight);
    timerListGroup_ = new Fl_Group(0, kHeaderHeight, kWindowWidth, kContentBottom - kHeaderHeight);
    timerCount_ = addLabel(18, 68, 272, 38, "NO ACTIVE TIMERS", 10, kMuted, kInterfaceBoldFont);
    newTimerButton_ = new Fl_Button(310, 68, 134, 38, "+  New timer");
    styleButton(newTimerButton_);
    newTimerButton_->callback(newTimerCallback, this);
    timerScroll_ = new Fl_Scroll(8, 116, 444, 430);
    timerScroll_->box(FL_NO_BOX);
    timerScroll_->color(kBackground);
    timerScroll_->type(Fl_Scroll::VERTICAL_ALWAYS);
    timerScroll_->end();
    timerListGroup_->end();

    timerEditorGroup_ = new Fl_Group(0, kHeaderHeight, kWindowWidth, kContentBottom - kHeaderHeight);
    timerEditorGroup_->hide();
    addPanel(12, 62, 436, 116);
    addLabel(24, 68, 410, 16, "TIMER DETAILS", 10, kMuted, kInterfaceBoldFont);
    addLabel(24, 88, 54, 28, "Name", 11, kText);
    timerName_ = new Fl_Input(82, 86, 352, 30);
    timerHours_ = new TimeSpinner(24, 142, 122, 30);
    timerMinutes_ = new TimeSpinner(169, 142, 122, 30);
    timerSeconds_ = new TimeSpinner(312, 142, 122, 30);
    timerHours_->range(0, 99);
    timerMinutes_->range(0, 59);
    timerSeconds_->range(0, 59);
    addLabel(24, 124, 122, 17, "Hours", 9, kMuted);
    addLabel(169, 124, 122, 17, "Minutes", 9, kMuted);
    addLabel(312, 124, 122, 17, "Seconds", 9, kMuted);

    addPanel(12, 186, 436, 82);
    addLabel(24, 192, 410, 16, "NOTIFICATION SOUND", 10, kMuted, kInterfaceBoldFont);
    timerSound_ = new Fl_Input(24, 210, 282, 28);
    auto* browseSound = new Fl_Button(314, 210, 56, 28, "...");
    auto* previewSound = new Fl_Button(378, 210, 56, 28, "Play");
    styleCardButton(browseSound);
    styleCardButton(previewSound);
    browseSound->callback(browseTimerSoundCallback, this);
    previewSound->callback(previewTimerSoundCallback, this);
    auto* defaultSound = new Fl_Button(202, 240, 112, 24, "Use default");
    auto* noSound = new Fl_Button(322, 240, 112, 24, "No sound");
    styleCardButton(defaultSound);
    styleCardButton(noSound);
    defaultSound->callback(defaultTimerSoundCallback, this);
    noSound->callback(noTimerSoundCallback, this);
    addPanel(12, 276, 436, 224);
    addLabel(24, 282, 410, 16, "COMPLETION ACTION", 10, kMuted, kInterfaceBoldFont);
    timerCommandEnabled_ = new Fl_Check_Button(24, 300, 260, 26, "Run command on completion");
    timerCommandEnabled_->color(kPanel);
    timerCommandEnabled_->callback(commandToggleCallback, this);
    timerCommandHint_ = addLabel(42, 336, 376, 34,
                                 "Enable this option to launch an executable or script when the timer finishes.",
                                 10, kMuted);
    timerCommandFields_ = new Fl_Group(12, 326, 436, 140);
    timerCommandTarget_ = new Fl_Input(104, 332, 274, 28, "Target");
    auto* browseCommand = new Fl_Button(386, 332, 48, 28, "...");
    styleButton(browseCommand);
    browseCommand->callback([](Fl_Widget*, void* data) {
        auto* app = static_cast<App*>(data);
        app->isDialogOpen_ = true;
        Fl_Native_File_Chooser chooser;
        chooser.title("Choose command target");
        chooser.filter("Programs and scripts\t*.{exe,bat,cmd,ps1}");
        if (chooser.show() == 0) app->timerCommandTarget_->value(chooser.filename());
        app->isDialogOpen_ = false;
    }, this);
    timerCommandArguments_ = new Fl_Input(104, 368, 330, 28, "Arguments");
    timerCommandWorkingDirectory_ = new Fl_Input(104, 404, 330, 28, "Working dir");
    timerCommandVisible_ = new Fl_Check_Button(24, 440, 280, 26, "Show launched program window");
    timerCommandVisible_->color(kPanel);
    timerCommandFields_->end();
    auto* cancel = new Fl_Button(16, 510, 204, 38, "Cancel");
    auto* save = new Fl_Button(240, 510, 204, 38, "Save and start");
    styleButton(cancel);
    styleButton(save, kAccent);
    cancel->callback(cancelTimerCallback, this);
    save->callback(saveTimerCallback, this);
    timerEditorGroup_->end();
    tabs_[0]->end();
}

void App::buildAlarmTab() {
    tabs_[1] = new Fl_Group(0, kHeaderHeight, kWindowWidth, kContentBottom - kHeaderHeight);
    tabs_[1]->hide();
    alarmListGroup_ = new Fl_Group(0, kHeaderHeight, kWindowWidth, kContentBottom - kHeaderHeight);
    alarmCount_ = addLabel(18, 68, 272, 38, "NO ENABLED ALARMS", 10, kMuted, kInterfaceBoldFont);
    newAlarmButton_ = new Fl_Button(310, 68, 134, 38, "+  New alarm");
    styleButton(newAlarmButton_);
    newAlarmButton_->callback(newAlarmCallback, this);
    alarmScroll_ = new Fl_Scroll(8, 116, 444, 430);
    alarmScroll_->box(FL_NO_BOX);
    alarmScroll_->color(kBackground);
    alarmScroll_->type(Fl_Scroll::VERTICAL_ALWAYS);
    alarmScroll_->end();
    alarmListGroup_->end();

    alarmEditorGroup_ = new Fl_Group(0, kHeaderHeight, kWindowWidth, kContentBottom - kHeaderHeight);
    alarmEditorGroup_->hide();
    addPanel(12, 62, 436, 116);
    addLabel(24, 68, 410, 16, "ALARM DETAILS", 10, kMuted, kInterfaceBoldFont);
    addLabel(24, 88, 54, 28, "Name", 11, kText);
    alarmName_ = new Fl_Input(82, 86, 352, 30);
    alarmHours_ = new TimeSpinner(24, 142, 122, 30);
    alarmMinutes_ = new TimeSpinner(169, 142, 122, 30);
    alarmSeconds_ = new TimeSpinner(312, 142, 122, 30);
    alarmHours_->range(0, 23);
    alarmMinutes_->range(0, 59);
    alarmSeconds_->range(0, 59);
    addLabel(24, 124, 122, 17, "Hours", 9, kMuted);
    addLabel(169, 124, 122, 17, "Minutes", 9, kMuted);
    addLabel(312, 124, 122, 17, "Seconds", 9, kMuted);

    addPanel(12, 186, 436, 88);
    addLabel(24, 192, 410, 16, "SCHEDULE", 10, kMuted, kInterfaceBoldFont);
    alarmMode_ = new Fl_Choice(24, 210, 410, 28);
    alarmMode_->add("Next occurrence|Specific date|Selected weekdays");
    alarmMode_->value(0);
    alarmMode_->callback(alarmModeCallback, this);
    alarmDateFields_ = new Fl_Group(12, 240, 436, 32);
    addLabel(24, 240, 98, 26, "Date  Y / M / D", 9, kMuted);
    alarmYear_ = new TimeSpinner(126, 240, 96, 28);
    alarmMonth_ = new TimeSpinner(232, 240, 92, 28);
    alarmDay_ = new TimeSpinner(334, 240, 100, 28);
    alarmYear_->range(2020, 2200);
    alarmMonth_->range(1, 12);
    alarmDay_->range(1, 31);
    alarmDateFields_->end();
    alarmWeekdayFields_ = new Fl_Group(12, 240, 436, 32);
    constexpr std::array<const char*, 7> days{"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    for (int index = 0; index < 7; ++index) {
        alarmWeekdays_[index] = new Fl_Check_Button(18 + index * 60, 242, 58, 24, days[index]);
        alarmWeekdays_[index]->color(kPanel);
    }
    alarmWeekdayFields_->end();

    addPanel(12, 282, 436, 82);
    addLabel(24, 288, 410, 16, "NOTIFICATION SOUND", 10, kMuted, kInterfaceBoldFont);
    alarmSound_ = new Fl_Input(24, 306, 282, 28);
    auto* browseSound = new Fl_Button(314, 306, 56, 28, "...");
    auto* previewSound = new Fl_Button(378, 306, 56, 28, "Play");
    styleCardButton(browseSound);
    styleCardButton(previewSound);
    browseSound->callback(browseAlarmSoundCallback, this);
    previewSound->callback(previewAlarmSoundCallback, this);
    auto* defaultSound = new Fl_Button(202, 336, 112, 24, "Use default");
    auto* noSound = new Fl_Button(322, 336, 112, 24, "No sound");
    styleCardButton(defaultSound);
    styleCardButton(noSound);
    defaultSound->callback(defaultAlarmSoundCallback, this);
    noSound->callback(noAlarmSoundCallback, this);
    addPanel(12, 372, 436, 144);
    addLabel(24, 378, 410, 16, "COMPLETION ACTION", 10, kMuted, kInterfaceBoldFont);
    alarmCommandEnabled_ = new Fl_Check_Button(24, 396, 260, 24, "Run command on completion");
    alarmCommandEnabled_->color(kPanel);
    alarmCommandEnabled_->callback(commandToggleCallback, this);
    alarmCommandHint_ = addLabel(42, 426, 376, 34,
                                 "Enable this option to launch an executable or script when the alarm fires.",
                                 10, kMuted);
    alarmCommandFields_ = new Fl_Group(12, 418, 436, 96);
    alarmCommandTarget_ = new Fl_Input(104, 420, 274, 22, "Target");
    auto* browseCommand = new Fl_Button(386, 420, 48, 22, "...");
    styleButton(browseCommand);
    browseCommand->callback([](Fl_Widget*, void* data) {
        auto* app = static_cast<App*>(data);
        app->isDialogOpen_ = true;
        Fl_Native_File_Chooser chooser;
        chooser.title("Choose command target");
        chooser.filter("Programs and scripts\t*.{exe,bat,cmd,ps1}");
        if (chooser.show() == 0) app->alarmCommandTarget_->value(chooser.filename());
        app->isDialogOpen_ = false;
    }, this);
    alarmCommandArguments_ = new Fl_Input(104, 444, 330, 22, "Arguments");
    alarmCommandWorkingDirectory_ = new Fl_Input(104, 468, 330, 22, "Working dir");
    alarmCommandVisible_ = new Fl_Check_Button(24, 492, 280, 22, "Show launched program window");
    alarmCommandVisible_->color(kPanel);
    alarmCommandFields_->end();
    auto* cancel = new Fl_Button(16, 520, 204, 32, "Cancel");
    auto* save = new Fl_Button(240, 520, 204, 32, "Save and enable");
    styleButton(cancel);
    styleButton(save, kAccent);
    cancel->callback(cancelAlarmCallback, this);
    save->callback(saveAlarmCallback, this);
    alarmEditorGroup_->end();
    tabs_[1]->end();
}

void App::buildStopwatchTab() {
    tabs_[2] = new Fl_Group(0, kHeaderHeight, kWindowWidth, kContentBottom - kHeaderHeight);
    tabs_[2]->hide();
    stopwatchState_ = addLabel(16, 70, 428, 24, "\xE2\x96\xA0  READY", 10, kCompleted, kInterfaceBoldFont);
    stopwatchState_->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE);
    stopwatchDisplay_ = addLabel(48, 96, 280, 70, "00:00:00", 52, kText, kDisplayFont);
    stopwatchDisplay_->align(FL_ALIGN_RIGHT | FL_ALIGN_INSIDE);
    stopwatchCentiseconds_ = addLabel(328, 112, 84, 50, ".00", 28, kMuted, kDisplayFont);
    stopwatchCentiseconds_->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    stopwatchRail_ = new Fl_Box(116, 171, 228, 4);
    stopwatchRail_->box(FL_FLAT_BOX);
    stopwatchRail_->color(kCompleted);
    stopwatchStartPause_ = new Fl_Button(16, 192, 132, 42, "Start");
    auto* lap = new Fl_Button(164, 192, 132, 42, "Lap");
    auto* reset = new Fl_Button(312, 192, 132, 42, "Reset");
    styleButton(stopwatchStartPause_, kAccent);
    styleButton(lap);
    styleButton(reset, kDanger);
    stopwatchStartPause_->callback(stopwatchStartCallback, this);
    lap->callback(stopwatchLapCallback, this);
    reset->callback(stopwatchResetCallback, this);
    addLabel(16, 250, 428, 24, "LAPS", 10, kMuted, kInterfaceBoldFont);
    addRule(16, 276, 428);
    lapList_ = new Fl_Browser(16, 284, 428, 250);
    lapList_->box(FL_FLAT_BOX);
    lapList_->color(kBackground);
    lapList_->textcolor(kText);
    lapList_->textfont(kDisplayFont);
    lapList_->textsize(12);
    tabs_[2]->end();
}

void App::buildSettingsTab() {
    tabs_[3] = new Fl_Group(0, kHeaderHeight, kWindowWidth, kContentBottom - kHeaderHeight);
    tabs_[3]->hide();
    addLabel(20, 64, 420, 18, "STARTUP", 10, kMuted, kInterfaceBoldFont);
    autoStart_ = new Fl_Check_Button(20, 82, 300, 30, "Launch at Windows startup");
    autoStart_->color(kBackground);
    autoStart_->callback(autoStartCallback, this);
    addRule(20, 122, 420);
    addLabel(20, 136, 420, 18, "SOUND", 10, kMuted, kInterfaceBoldFont);
    addLabel(20, 160, 420, 22, "Global volume", 12, kText, kInterfaceFont);
    volumeSlider_ = new Fl_Value_Slider(20, 186, 420, 30);
    volumeSlider_->type(FL_HOR_NICE_SLIDER);
    volumeSlider_->range(0, 100);
    volumeSlider_->step(1);
    volumeSlider_->callback(volumeCallback, this);
    addLabel(20, 226, 420, 22, "Default sound for new items", 12, kText, kInterfaceFont);
    defaultSoundInput_ = new Fl_Input(20, 254, 356, 30);
    defaultSoundInput_->readonly(1);
    auto* browse = new Fl_Button(384, 254, 56, 30, "...");
    styleButton(browse);
    browse->callback(browseDefaultSoundCallback, this);
    auto* noDefaultSound = new Fl_Button(320, 292, 120, 28, "No sound");
    styleButton(noDefaultSound);
    noDefaultSound->callback(noDefaultSoundCallback, this);
    addRule(20, 340, 420);
    addLabel(20, 352, 420, 18, "SAVED DATA", 10, kMuted, kInterfaceBoldFont);
    auto* reset = new Fl_Button(20, 378, 420, 38, "Reset saved alarms and timers");
    addRule(20, 448, 420);
    addLabel(20, 460, 420, 18, "APPLICATION", 10, kMuted, kInterfaceBoldFont);
    auto* exit = new Fl_Button(20, 486, 420, 38, "Exit TimerTool");
    styleButton(reset, kDanger);
    styleButton(exit);
    reset->callback(resetDataCallback, this);
    exit->callback(exitCallback, this);
    tabs_[3]->end();
}

void App::buildCompletionWindow() {
    completionWindow_ = new Fl_Double_Window(400, 220);
    completionWindow_->border(0);
    completionWindow_->color(kCompletionBackground);
    completionWindow_->callback(dismissCallback, this);
    auto* topSignal = new Fl_Box(0, 0, 400, 5);
    topSignal->box(FL_FLAT_BOX);
    topSignal->color(kCompletionSignal);
    auto* bottomSignal = new Fl_Box(0, 215, 400, 5);
    bottomSignal->box(FL_FLAT_BOX);
    bottomSignal->color(kCompletionSignal);
    completionType_ = addLabel(20, 12, 176, 20, "TIMER", 10, kCompletionMuted, kInterfaceBoldFont);
    completionQueue_ = addLabel(204, 12, 176, 20, "", 10, kCompletionMuted, kInterfaceFont);
    completionQueue_->align(FL_ALIGN_RIGHT | FL_ALIGN_INSIDE);
    completionHeadline_ = addLabel(20, 35, 360, 43, "TIME'S UP", 34, kCompletionText, kDisplayBoldFont);
    completionHeadline_->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE);
    completionName_ = addLabel(20, 78, 360, 30, "Timer", 16, kCompletionText, kInterfaceBoldFont);
    completionName_->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
    completionErrorBand_ = new Fl_Box(16, 116, 368, 30);
    completionErrorBand_->box(FL_FLAT_BOX);
    completionErrorBand_->color(kWarningBackground);
    completionError_ = addLabel(26, 116, 348, 30, "", 10, kDanger, kInterfaceBoldFont);
    completionErrorBand_->hide();
    completionError_->hide();
    auto* silenceButton = new Fl_Button(22, 164, 166, 38, "Silence");
    auto* dismissButton = new Fl_Button(212, 164, 166, 38, "Dismiss");
    silenceButton->box(FL_BORDER_BOX);
    silenceButton->color(kCompletionBackground);
    silenceButton->selection_color(fl_lighter(kCompletionBackground));
    silenceButton->labelcolor(kCompletionText);
    silenceButton->labelfont(kInterfaceFont);
    dismissButton->box(FL_BORDER_BOX);
    dismissButton->color(kCompletionText);
    dismissButton->selection_color(kCompletionSignal);
    dismissButton->labelcolor(kCompletionBackground);
    dismissButton->labelfont(kInterfaceBoldFont);
    silenceButton->callback(silenceCallback, this);
    dismissButton->callback(dismissCallback, this);
    completionWindow_->end();
}

void App::navigationCallback(Fl_Widget* widget, void* data) {
    auto* application = static_cast<App*>(data);
    for (int index = 0; index < 4; ++index) {
        if (application->navigationButtons_[index] == widget) {
            application->selectTab(index);
            return;
        }
    }
}

void App::selectTab(int index) {
    audio_.stop();
    for (int current = 0; current < 4; ++current) {
        if (current == index) {
            tabs_[current]->show();
            navigationButtons_[current]->color(kBackground);
            navigationButtons_[current]->labelfont(kInterfaceBoldFont);
            navigationIndicators_[current]->show();
        } else {
            tabs_[current]->hide();
            navigationButtons_[current]->color(kPanel);
            navigationButtons_[current]->labelfont(kInterfaceFont);
            navigationIndicators_[current]->hide();
        }
    }
    activeTab_ = index;
    constexpr std::array<const char*, 4> titles{"Timer", "Alarm", "Stopwatch", "Settings"};
    tabTitle_->copy_label(titles[index]);
    if (index == 3) {
        refreshSettings();
    }
    mainWindow_->redraw();
}

void App::updateAlarmScheduleControls() {
    if (!alarmMode_ || !alarmDateFields_ || !alarmWeekdayFields_) {
        return;
    }
    const int mode = alarmMode_->value();
    if (mode == static_cast<int>(AlarmMode::specificDate)) {
        alarmDateFields_->show();
    } else {
        alarmDateFields_->hide();
    }
    if (mode == static_cast<int>(AlarmMode::selectedWeekdays)) {
        alarmWeekdayFields_->show();
    } else {
        alarmWeekdayFields_->hide();
    }
    alarmEditorGroup_->redraw();
}

void App::updateCommandControls() {
    if (timerCommandFields_) {
        if (timerCommandEnabled_->value()) {
            timerCommandFields_->show();
            timerCommandHint_->hide();
        } else {
            timerCommandFields_->hide();
            timerCommandHint_->show();
        }
    }
    if (alarmCommandFields_) {
        if (alarmCommandEnabled_->value()) {
            alarmCommandFields_->show();
            alarmCommandHint_->hide();
        } else {
            alarmCommandFields_->hide();
            alarmCommandHint_->show();
        }
    }
    if (timerEditorGroup_) timerEditorGroup_->redraw();
    if (alarmEditorGroup_) alarmEditorGroup_->redraw();
}

void App::refreshAll() {
    rebuildTimerList();
    rebuildAlarmList();
    refreshSettings();
    updateStopwatchDisplay();
    showCurrentCompletion();
}

void App::rebuildTimerList() {
    const int horizontalPosition = timerScroll_->xposition();
    const int scrollPosition = timerScroll_->yposition();
    timerCardViews_.clear();
    timerScroll_->clear();
    timerActions_.clear();
    timerScroll_->begin();

    std::vector<Timer*> sorted;
    for (auto& timer : timers_) sorted.push_back(&timer);
    const auto activeCount = std::count_if(timers_.begin(), timers_.end(), [](const Timer& timer) {
        return timer.state == TimerState::running;
    });
    const auto timerLabel = activeCount > 0 ? "Timer (" + std::to_string(activeCount) + ')' : "Timer";
    navigationButtons_[0]->copy_label(timerLabel.c_str());
    const auto now = currentEpochMillis();
    std::stable_sort(sorted.begin(), sorted.end(), [now](const Timer* left, const Timer* right) {
        const auto rank = [](TimerState state) { return state == TimerState::running ? 0 : state == TimerState::paused ? 1 : 2; };
        if (rank(left->state) != rank(right->state)) return rank(left->state) < rank(right->state);
        if (left->state == TimerState::running && left->deadline != right->deadline) return left->deadline < right->deadline;
        return left->creationOrder < right->creationOrder;
    });

    if (sorted.empty()) {
        timerCount_->hide();
        newTimerButton_->resize(16, 68, 428, 38);
        styleButton(newTimerButton_, kAccent);
    } else {
        timerCount_->show();
        const auto activeLabel = std::to_string(activeCount) +
                                 (activeCount == 1 ? " ACTIVE TIMER" : " ACTIVE TIMERS");
        timerCount_->copy_label(activeLabel.c_str());
        timerCount_->labelcolor(activeCount > 0 ? kAccent : kMuted);
        newTimerButton_->resize(310, 68, 134, 38);
        styleButton(newTimerButton_);
    }

    int y = 122;
    if (sorted.empty()) {
        auto* emptyTitle = addLabel(28, y + 54, 390, 30, "Nothing is counting down", 18, kText, kDisplayFont);
        emptyTitle->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE);
        auto* emptyHint = addLabel(48, y + 88, 350, 42,
                                   "Create a timer and its remaining time will stay readable here at a glance.",
                                   12, kMuted);
        emptyHint->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
        y += 170;
    }
    for (std::size_t timerIndex = 0; timerIndex < sorted.size(); ++timerIndex) {
        const auto* timer = sorted[timerIndex];
        const auto remainingSeconds = timerRemainingSeconds(*timer, now);
        const bool isLead = timerIndex == 0 && timer->state != TimerState::completed;
        const bool isMissingSound = !timer->soundPath.empty() && !std::filesystem::is_regular_file(timer->soundPath);
        const bool isMissingCommand = timer->command.isEnabled &&
                                      !std::filesystem::is_regular_file(
                                          expandEnvironment(utf8ToWide(timer->command.target)));
        std::string warning;
        if (isMissingSound) {
            warning = "Missing sound";
        }
        if (isMissingCommand) {
            if (!warning.empty()) {
                warning += "  \xC2\xB7  ";
            }
            warning += "Missing command";
        }
        if (!timer->commandError.empty()) {
            if (!warning.empty()) {
                warning += "  \xC2\xB7  ";
            }
            warning += timer->commandError;
        }
        const bool hasWarning = !warning.empty();
        const int baseHeight = timer->state == TimerState::completed ? 104 : isLead ? 144 : 126;
        const int rowHeight = baseHeight + (hasWarning ? 24 : 0);

        auto* row = new Fl_Box(16, y, 410, rowHeight);
        row->box(FL_FLAT_BOX);
        row->color(isLead ? kPanel : kBackground);
        auto* stateRail = new Fl_Box(16, y, 5, rowHeight - 1);
        stateRail->box(FL_FLAT_BOX);
        const Fl_Color stateColor = timer->state == TimerState::running
                                        ? kAccent
                                        : timer->state == TimerState::paused ? kPaused : kCompleted;
        stateRail->color(stateColor);
        addRule(16, y + rowHeight - 1, 410);
        if (hasWarning) {
            auto* warningRail = new Fl_Box(422, y, 4, rowHeight - 1);
            warningRail->box(FL_FLAT_BOX);
            warningRail->color(kDanger);
        }

        auto* nameLabel = addLabel(34, y + 8, 204, 22, timer->name, isLead ? 15 : 13, kText,
                                   kInterfaceBoldFont);
        nameLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP);
        nameLabel->copy_tooltip(timer->name.c_str());
        const std::string state = timer->state == TimerState::running
                                      ? "\xE2\x96\xB6  RUNNING"
                                      : timer->state == TimerState::paused ? "\xE2\x85\xA1  PAUSED"
                                                                            : "\xE2\x96\xA0  DONE";
        auto* stateLabel = addLabel(244, y + 8, 164, 20, state, 10, stateColor, kInterfaceBoldFont);
        stateLabel->align(FL_ALIGN_RIGHT | FL_ALIGN_INSIDE);

        const int timeSize = timer->state == TimerState::completed ? 30 : isLead ? 50 : 38;
        const int timeHeight = timer->state == TimerState::completed ? 36 : isLead ? 54 : 42;
        auto* remainingTime = addLabel(34, y + 31, 250, timeHeight, formatDuration(remainingSeconds),
                                       timeSize, timer->state == TimerState::completed ? kCompleted : kText,
                                       remainingSeconds <= 10 && timer->state == TimerState::running
                                           ? kDisplayBoldFont
                                           : kDisplayFont);
        const int railY = timer->state == TimerState::completed ? y + 67 : isLead ? y + 86 : y + 74;
        auto* progress = new CountdownRail(34, railY, 214, 10, timer->durationSeconds, remainingSeconds, timer->state);
        timerCardViews_.push_back({timer->id, remainingTime, progress});

        std::string details = "Set for " + formatDuration(timer->durationSeconds);
        if (!timer->soundPath.empty()) {
            details += "  \xC2\xB7  sound";
        }
        if (timer->command.isEnabled) {
            details += "  \xC2\xB7  command";
        }
        if (hasWarning) {
            auto* warningBand = new Fl_Box(28, y + rowHeight - 58, 380, 22);
            warningBand->box(FL_FLAT_BOX);
            warningBand->color(kWarningBackground);
            addLabel(36, y + rowHeight - 58, 364, 22, "\xE2\x96\xB2 !  " + warning, 9, kDanger,
                     kInterfaceBoldFont);
        } else {
            addLabel(34, y + rowHeight - 34, 180, 28, details, 9, kMuted);
        }

        constexpr std::array<std::pair<ActionKind, const char*>, 4> actions{{
            {ActionKind::pauseTimer, "Pause"}, {ActionKind::restartTimer, "Restart"},
            {ActionKind::editTimer, "Edit"}, {ActionKind::deleteTimer, "Delete"}}};
        for (int index = 0; index < 4; ++index) {
            const char* label = actions[index].second;
            if (index == 0 && timer->state == TimerState::paused) {
                label = "Resume";
            } else if (index == 0 && timer->state == TimerState::completed) {
                label = "Start";
            }
            auto* button = new Fl_Button(220 + index * 47, y + rowHeight - 34, 44, 28, label);
            styleButton(button, actions[index].first == ActionKind::deleteTimer ? kDanger : kPanel);
            button->labelsize(9);
            auto context = std::make_unique<ItemAction>(ItemAction{this, actions[index].first, timer->id});
            button->callback(itemActionCallback, context.get());
            timerActions_.push_back(std::move(context));
        }
        y += rowHeight + 8;
    }
    auto* extent = new Fl_Box(16, y, 410, 1);
    extent->box(FL_NO_BOX);
    timerScroll_->end();
    timerScroll_->redraw();
    timerScroll_->scroll_to(horizontalPosition, scrollPosition);
}

void App::rebuildAlarmList() {
    const int horizontalPosition = alarmScroll_->xposition();
    const int scrollPosition = alarmScroll_->yposition();
    alarmCardViews_.clear();
    alarmScroll_->clear();
    alarmActions_.clear();
    alarmScroll_->begin();
    std::vector<Alarm*> sorted;
    for (auto& alarm : alarms_) sorted.push_back(&alarm);
    const auto activeCount = std::count_if(alarms_.begin(), alarms_.end(), [](const Alarm& alarm) {
        return alarm.isEnabled;
    });
    const auto alarmLabel = activeCount > 0 ? "Alarm (" + std::to_string(activeCount) + ')' : "Alarm";
    navigationButtons_[1]->copy_label(alarmLabel.c_str());
    std::stable_sort(sorted.begin(), sorted.end(), [](const Alarm* left, const Alarm* right) {
        if (left->isEnabled != right->isEnabled) return left->isEnabled > right->isEnabled;
        if (left->isEnabled && left->nextOccurrence != right->nextOccurrence) return left->nextOccurrence < right->nextOccurrence;
        return left->creationOrder < right->creationOrder;
    });

    if (sorted.empty()) {
        alarmCount_->hide();
        newAlarmButton_->resize(16, 68, 428, 38);
        styleButton(newAlarmButton_, kAccent);
    } else {
        alarmCount_->show();
        const auto activeLabel = std::to_string(activeCount) +
                                 (activeCount == 1 ? " ENABLED ALARM" : " ENABLED ALARMS");
        alarmCount_->copy_label(activeLabel.c_str());
        alarmCount_->labelcolor(activeCount > 0 ? kAccent : kMuted);
        newAlarmButton_->resize(310, 68, 134, 38);
        styleButton(newAlarmButton_);
    }

    int y = 122;
    if (sorted.empty()) {
        auto* emptyTitle = addLabel(28, y + 54, 390, 30, "No alarms are set", 18, kText, kDisplayFont);
        emptyTitle->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE);
        auto* emptyHint = addLabel(48, y + 88, 350, 42,
                                   "Create an alarm and the next wall-clock event will be shown here.", 12, kMuted);
        emptyHint->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
        y += 170;
    }
    for (std::size_t alarmIndex = 0; alarmIndex < sorted.size(); ++alarmIndex) {
        const auto* alarm = sorted[alarmIndex];
        const bool isLead = alarmIndex == 0 && alarm->isEnabled;
        const bool isMissingSound = !alarm->soundPath.empty() && !std::filesystem::is_regular_file(alarm->soundPath);
        const bool isMissingCommand = alarm->command.isEnabled &&
                                      !std::filesystem::is_regular_file(
                                          expandEnvironment(utf8ToWide(alarm->command.target)));
        std::string warning;
        if (isMissingSound) {
            warning = "Missing sound";
        }
        if (isMissingCommand) {
            if (!warning.empty()) {
                warning += "  \xC2\xB7  ";
            }
            warning += "Missing command";
        }
        if (!alarm->commandError.empty()) {
            if (!warning.empty()) {
                warning += "  \xC2\xB7  ";
            }
            warning += alarm->commandError;
        }
        const bool hasWarning = !warning.empty();
        const int baseHeight = !alarm->isEnabled ? 104 : isLead ? 140 : 122;
        const int rowHeight = baseHeight + (hasWarning ? 24 : 0);

        auto* row = new Fl_Box(16, y, 410, rowHeight);
        row->box(FL_FLAT_BOX);
        row->color(isLead ? kPanel : kBackground);
        auto* stateRail = new Fl_Box(16, y, 5, rowHeight - 1);
        stateRail->box(FL_FLAT_BOX);
        stateRail->color(alarm->isEnabled ? kAccent : kCompleted);
        addRule(16, y + rowHeight - 1, 410);
        if (hasWarning) {
            auto* warningRail = new Fl_Box(422, y, 4, rowHeight - 1);
            warningRail->box(FL_FLAT_BOX);
            warningRail->color(kDanger);
        }

        auto* nameLabel = addLabel(34, y + 8, 210, 22, alarm->name, isLead ? 15 : 13, kText,
                                   kInterfaceBoldFont);
        nameLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP);
        nameLabel->copy_tooltip(alarm->name.c_str());
        auto* stateLabel = addLabel(248, y + 8, 160, 20,
                                    alarm->isEnabled ? "\xE2\x97\x8F  ENABLED" : "\xE2\x97\x8B  OFF", 10,
                                    alarm->isEnabled ? kAccent : kCompleted, kInterfaceBoldFont);
        stateLabel->align(FL_ALIGN_RIGHT | FL_ALIGN_INSIDE);

        std::ostringstream time;
        time << std::setfill('0') << std::setw(2) << alarm->hour << ':' << std::setw(2) << alarm->minute << ':'
             << std::setw(2) << alarm->second;
        addLabel(34, y + 31, 210, isLead ? 54 : 42, time.str(), isLead ? 48 : alarm->isEnabled ? 38 : 32,
                 alarm->isEnabled ? kText : kCompleted, kDisplayFont);

        std::string nextText = alarm->isEnabled ? formatLocalDateTime(alarm->nextOccurrence) : "Not scheduled";
        if (alarm->isEnabled) {
            const auto minutesUntil = std::max<EpochMillis>(0, alarm->nextOccurrence - currentEpochMillis()) / 60'000;
            nextText += "\nin " + std::to_string(minutesUntil) + " min";
        }
        auto* nextOccurrence = addLabel(252, y + 34, 150, isLead ? 48 : 38, nextText, 9, kMuted);
        nextOccurrence->align(FL_ALIGN_RIGHT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
        alarmCardViews_.push_back({alarm->id, nextOccurrence});

        if (hasWarning) {
            auto* warningBand = new Fl_Box(28, y + rowHeight - 58, 380, 22);
            warningBand->box(FL_FLAT_BOX);
            warningBand->color(kWarningBackground);
            addLabel(36, y + rowHeight - 58, 364, 22, "\xE2\x96\xB2 !  " + warning, 9, kDanger,
                     kInterfaceBoldFont);
        } else {
            addLabel(34, y + rowHeight - 34, 210, 28, alarmRecurrenceSummary(*alarm), 9, kMuted);
        }

        constexpr std::array<std::pair<ActionKind, const char*>, 3> actions{{
            {ActionKind::toggleAlarm, "Toggle"}, {ActionKind::editAlarm, "Edit"}, {ActionKind::deleteAlarm, "Delete"}}};
        for (int index = 0; index < 3; ++index) {
            auto* button = new Fl_Button(254 + index * 51, y + rowHeight - 34, 48, 28, actions[index].second);
            styleButton(button, actions[index].first == ActionKind::deleteAlarm ? kDanger : kPanel);
            button->labelsize(9);
            auto context = std::make_unique<ItemAction>(ItemAction{this, actions[index].first, alarm->id});
            button->callback(itemActionCallback, context.get());
            alarmActions_.push_back(std::move(context));
        }
        y += rowHeight + 8;
    }
    auto* extent = new Fl_Box(16, y, 410, 1);
    extent->box(FL_NO_BOX);
    alarmScroll_->end();
    alarmScroll_->redraw();
    alarmScroll_->scroll_to(horizontalPosition, scrollPosition);
}

void App::updateListCountdowns(EpochMillis now) {
    for (const auto& view : timerCardViews_) {
        const auto timer = std::find_if(timers_.begin(), timers_.end(), [&view](const Timer& item) {
            return item.id == view.id;
        });
        if (timer == timers_.end()) {
            continue;
        }
        const auto remaining = timerRemainingSeconds(*timer, now);
        view.remainingTime->copy_label(formatDuration(remaining).c_str());
        view.remainingTime->labelfont(remaining <= 10 && timer->state == TimerState::running
                                          ? kDisplayBoldFont
                                          : kDisplayFont);
        view.progress->update(remaining, timer->state);
    }

    for (const auto& view : alarmCardViews_) {
        const auto alarm = std::find_if(alarms_.begin(), alarms_.end(), [&view](const Alarm& item) {
            return item.id == view.id;
        });
        if (alarm == alarms_.end()) {
            continue;
        }
        std::string text = alarm->isEnabled ? formatLocalDateTime(alarm->nextOccurrence) : "Not scheduled";
        if (alarm->isEnabled) {
            const auto minutesUntil = std::max<EpochMillis>(0, alarm->nextOccurrence - now) / 60'000;
            text += "\nin " + std::to_string(minutesUntil) + " min";
        }
        view.nextOccurrence->copy_label(text.c_str());
    }
}

void App::refreshSettings() {
    if (!autoStart_) return;
    autoStart_->value(isAutoStartEnabled() ? 1 : 0);
    volumeSlider_->value(volume_);
    defaultSoundInput_->value(defaultSound_.c_str());
}

void App::itemActionCallback(Fl_Widget*, void* data) {
    const auto* action = static_cast<ItemAction*>(data);
    switch (action->kind) {
    case ActionKind::pauseTimer:
    case ActionKind::restartTimer:
    case ActionKind::editTimer:
    case ActionKind::deleteTimer:
        action->application->performTimerAction(action->kind, action->id);
        break;
    default:
        action->application->performAlarmAction(action->kind, action->id);
        break;
    }
}

void App::openTimerEditor(std::int64_t id) {
    editingTimerId_ = id;
    const auto iterator = std::find_if(timers_.begin(), timers_.end(), [id](const Timer& timer) { return timer.id == id; });
    if (iterator == timers_.end()) {
        timerName_->value("");
        timerHours_->value(0);
        timerMinutes_->value(5);
        timerSeconds_->value(0);
        timerSound_->value(defaultSound_.c_str());
        timerCommandEnabled_->value(0);
        timerCommandTarget_->value("");
        timerCommandArguments_->value("");
        timerCommandWorkingDirectory_->value("");
        timerCommandVisible_->value(0);
    } else {
        timerName_->value(iterator->name.c_str());
        timerHours_->value(static_cast<double>(iterator->durationSeconds / 3600));
        timerMinutes_->value(static_cast<double>((iterator->durationSeconds % 3600) / 60));
        timerSeconds_->value(static_cast<double>(iterator->durationSeconds % 60));
        timerSound_->value(iterator->soundPath.c_str());
        timerCommandEnabled_->value(iterator->command.isEnabled);
        timerCommandTarget_->value(iterator->command.target.c_str());
        timerCommandArguments_->value(iterator->command.arguments.c_str());
        timerCommandWorkingDirectory_->value(iterator->command.workingDirectory.c_str());
        timerCommandVisible_->value(iterator->command.shouldShowWindow);
    }
    timerListGroup_->hide();
    timerEditorGroup_->show();
    updateCommandControls();
    tabTitle_->copy_label(id == 0 ? "New Timer" : "Edit Timer");
}

void App::closeTimerEditor() {
    audio_.stop();
    timerEditorGroup_->hide();
    timerListGroup_->show();
    tabTitle_->copy_label("Timer");
}

CommandConfig App::readCommandEditor(bool isAlarm) const {
    CommandConfig command;
    const auto* enabled = isAlarm ? alarmCommandEnabled_ : timerCommandEnabled_;
    const auto* target = isAlarm ? alarmCommandTarget_ : timerCommandTarget_;
    const auto* arguments = isAlarm ? alarmCommandArguments_ : timerCommandArguments_;
    const auto* working = isAlarm ? alarmCommandWorkingDirectory_ : timerCommandWorkingDirectory_;
    const auto* visible = isAlarm ? alarmCommandVisible_ : timerCommandVisible_;
    command.isEnabled = enabled->value() != 0;
    command.target = trim(target->value());
    command.arguments = arguments->value();
    command.workingDirectory = trim(working->value());
    command.shouldShowWindow = visible->value() != 0;
    return command;
}

bool App::validateCommand(const CommandConfig& command) {
    if (!command.isEnabled) return true;
    const auto target = std::filesystem::path{expandEnvironment(utf8ToWide(command.target))};
    const auto extension = target.extension().wstring();
    const bool isSupported = _wcsicmp(extension.c_str(), L".exe") == 0 || _wcsicmp(extension.c_str(), L".bat") == 0 ||
                             _wcsicmp(extension.c_str(), L".cmd") == 0 || _wcsicmp(extension.c_str(), L".ps1") == 0;
    if (!isSupported || !std::filesystem::is_regular_file(target)) {
        fl_alert("Choose an existing .exe, .bat, .cmd, or .ps1 target.");
        return false;
    }
    if (!command.workingDirectory.empty()) {
        const auto working = std::filesystem::path{expandEnvironment(utf8ToWide(command.workingDirectory))};
        if (!std::filesystem::is_directory(working)) {
            fl_alert("The command working directory does not exist.");
            return false;
        }
    }
    isDialogOpen_ = true;
    const bool accepted = fl_choice("This item will run the configured program automatically on completion.",
                                    "Cancel", "I understand", nullptr) == 1;
    isDialogOpen_ = false;
    return accepted;
}

void App::saveTimerEditor() {
    const auto duration = static_cast<std::int64_t>(timerHours_->value()) * 3600 +
                          static_cast<std::int64_t>(timerMinutes_->value()) * 60 +
                          static_cast<std::int64_t>(timerSeconds_->value());
    if (duration <= 0 || duration > 99 * 3600 + 59 * 60 + 59) {
        fl_alert("Timer duration must be between 00:00:01 and 99:59:59.");
        return;
    }
    auto command = readCommandEditor(false);
    if (!validateCommand(command)) return;

    const auto iterator = std::find_if(timers_.begin(), timers_.end(), [this](const Timer& timer) {
        return timer.id == editingTimerId_;
    });
    const auto now = currentEpochMillis();
    if (iterator == timers_.end()) {
        Timer timer;
        timer.name = trim(timerName_->value());
        if (timer.name.empty()) timer.name = defaultItemName(ItemType::timer, static_cast<int>(timers_.size()));
        timer.durationSeconds = duration;
        timer.remainingSeconds = duration;
        timer.deadline = now + duration * 1000;
        timer.state = TimerState::running;
        timer.soundPath = timerSound_->value();
        timer.command = std::move(command);
        timer.creationOrder = repository_.nextCreationOrder();
        repository_.saveTimer(timer);
        timers_.push_back(std::move(timer));
    } else {
        if (iterator->durationSeconds != duration) {
            isDialogOpen_ = true;
            const bool accepted = fl_choice("Changing duration restarts this timer from the new full duration.",
                                            "Cancel", "Restart", nullptr) == 1;
            isDialogOpen_ = false;
            if (!accepted) return;
            iterator->durationSeconds = duration;
            iterator->remainingSeconds = duration;
            iterator->deadline = now + duration * 1000;
            iterator->state = TimerState::running;
        }
        iterator->name = trim(timerName_->value());
        if (iterator->name.empty()) iterator->name = "Timer";
        iterator->soundPath = timerSound_->value();
        iterator->command = std::move(command);
        iterator->commandError.clear();
        repository_.saveTimer(*iterator);
    }
    closeTimerEditor();
    rebuildTimerList();
}

void App::performTimerAction(ActionKind kind, std::int64_t id) {
    const auto iterator = std::find_if(timers_.begin(), timers_.end(), [id](const Timer& timer) { return timer.id == id; });
    if (iterator == timers_.end()) return;
    const auto now = currentEpochMillis();
    if (kind == ActionKind::editTimer) {
        openTimerEditor(id);
        return;
    }
    if (kind == ActionKind::deleteTimer) {
        if (iterator->state == TimerState::running) {
            isDialogOpen_ = true;
            const bool accepted = fl_choice("Delete this running timer?", "Cancel", "Delete", nullptr) == 1;
            isDialogOpen_ = false;
            if (!accepted) return;
        }
        removeCompletions(ItemType::timer, id);
        repository_.deleteTimer(id);
        timers_.erase(iterator);
        rebuildTimerList();
        return;
    }
    if (kind == ActionKind::restartTimer) {
        iterator->remainingSeconds = iterator->durationSeconds;
        iterator->deadline = now + iterator->durationSeconds * 1000;
        iterator->state = TimerState::running;
        iterator->commandError.clear();
    } else if (iterator->state == TimerState::running) {
        iterator->remainingSeconds = timerRemainingSeconds(*iterator, now);
        iterator->state = TimerState::paused;
    } else {
        const auto remaining = iterator->state == TimerState::completed ? iterator->durationSeconds : iterator->remainingSeconds;
        iterator->remainingSeconds = remaining;
        iterator->deadline = now + remaining * 1000;
        iterator->state = TimerState::running;
    }
    repository_.saveTimer(*iterator);
    rebuildTimerList();
}

void App::openAlarmEditor(std::int64_t id) {
    editingAlarmId_ = id;
    const auto iterator = std::find_if(alarms_.begin(), alarms_.end(), [id](const Alarm& alarm) { return alarm.id == id; });
    const auto now = std::time(nullptr);
    std::tm local{};
    localtime_s(&local, &now);
    if (iterator == alarms_.end()) {
        alarmName_->value("");
        alarmHours_->value(local.tm_hour);
        alarmMinutes_->value(local.tm_min);
        alarmSeconds_->value(0);
        alarmMode_->value(0);
        alarmYear_->value(local.tm_year + 1900);
        alarmMonth_->value(local.tm_mon + 1);
        alarmDay_->value(local.tm_mday);
        for (auto* weekday : alarmWeekdays_) weekday->value(0);
        alarmSound_->value(defaultSound_.c_str());
        alarmCommandEnabled_->value(0);
        alarmCommandTarget_->value("");
        alarmCommandArguments_->value("");
        alarmCommandWorkingDirectory_->value("");
        alarmCommandVisible_->value(0);
    } else {
        alarmName_->value(iterator->name.c_str());
        alarmHours_->value(iterator->hour);
        alarmMinutes_->value(iterator->minute);
        alarmSeconds_->value(iterator->second);
        alarmMode_->value(static_cast<int>(iterator->mode));
        alarmYear_->value(iterator->year);
        alarmMonth_->value(iterator->month);
        alarmDay_->value(iterator->day);
        for (unsigned index = 0; index < alarmWeekdays_.size(); ++index)
            alarmWeekdays_[index]->value((iterator->weekdayMask & (1U << index)) != 0);
        alarmSound_->value(iterator->soundPath.c_str());
        alarmCommandEnabled_->value(iterator->command.isEnabled);
        alarmCommandTarget_->value(iterator->command.target.c_str());
        alarmCommandArguments_->value(iterator->command.arguments.c_str());
        alarmCommandWorkingDirectory_->value(iterator->command.workingDirectory.c_str());
        alarmCommandVisible_->value(iterator->command.shouldShowWindow);
    }
    alarmListGroup_->hide();
    alarmEditorGroup_->show();
    updateAlarmScheduleControls();
    updateCommandControls();
    tabTitle_->copy_label(id == 0 ? "New Alarm" : "Edit Alarm");
}

void App::closeAlarmEditor() {
    audio_.stop();
    alarmEditorGroup_->hide();
    alarmListGroup_->show();
    tabTitle_->copy_label("Alarm");
}

void App::saveAlarmEditor() {
    Alarm candidate;
    const auto iterator = std::find_if(alarms_.begin(), alarms_.end(), [this](const Alarm& alarm) {
        return alarm.id == editingAlarmId_;
    });
    if (iterator != alarms_.end()) candidate = *iterator;
    candidate.name = trim(alarmName_->value());
    if (candidate.name.empty()) candidate.name = iterator == alarms_.end()
                                                    ? defaultItemName(ItemType::alarm, static_cast<int>(alarms_.size()))
                                                    : "Alarm";
    candidate.hour = static_cast<int>(alarmHours_->value());
    candidate.minute = static_cast<int>(alarmMinutes_->value());
    candidate.second = static_cast<int>(alarmSeconds_->value());
    candidate.mode = static_cast<AlarmMode>(alarmMode_->value());
    candidate.year = static_cast<int>(alarmYear_->value());
    candidate.month = static_cast<int>(alarmMonth_->value());
    candidate.day = static_cast<int>(alarmDay_->value());
    candidate.weekdayMask = 0;
    for (unsigned index = 0; index < alarmWeekdays_.size(); ++index)
        if (alarmWeekdays_[index]->value()) candidate.weekdayMask |= 1U << index;
    if (candidate.mode == AlarmMode::selectedWeekdays && candidate.weekdayMask == 0) {
        fl_alert("Select at least one weekday.");
        return;
    }
    candidate.isEnabled = iterator == alarms_.end() ? true : iterator->isEnabled;
    candidate.soundPath = alarmSound_->value();
    candidate.command = readCommandEditor(true);
    if (!validateCommand(candidate.command)) return;
    candidate.commandError.clear();
    const bool shouldRemainEnabled = candidate.isEnabled;
    candidate.isEnabled = true;
    const auto next = calculateNextOccurrence(candidate, currentEpochMillis());
    if (!next) {
        fl_alert("The selected alarm schedule has no future occurrence.");
        return;
    }
    candidate.isEnabled = shouldRemainEnabled;
    candidate.nextOccurrence = shouldRemainEnabled ? *next : 0;
    if (iterator == alarms_.end()) {
        candidate.creationOrder = repository_.nextCreationOrder();
        repository_.saveAlarm(candidate);
        alarms_.push_back(std::move(candidate));
    } else {
        *iterator = std::move(candidate);
        repository_.saveAlarm(*iterator);
    }
    closeAlarmEditor();
    rebuildAlarmList();
}

void App::performAlarmAction(ActionKind kind, std::int64_t id) {
    const auto iterator = std::find_if(alarms_.begin(), alarms_.end(), [id](const Alarm& alarm) { return alarm.id == id; });
    if (iterator == alarms_.end()) return;
    if (kind == ActionKind::editAlarm) {
        openAlarmEditor(id);
        return;
    }
    if (kind == ActionKind::deleteAlarm) {
        if (iterator->isEnabled) {
            isDialogOpen_ = true;
            const bool accepted = fl_choice("Delete this enabled alarm?", "Cancel", "Delete", nullptr) == 1;
            isDialogOpen_ = false;
            if (!accepted) return;
        }
        removeCompletions(ItemType::alarm, id);
        repository_.deleteAlarm(id);
        alarms_.erase(iterator);
        rebuildAlarmList();
        return;
    }
    iterator->isEnabled = !iterator->isEnabled;
    if (iterator->isEnabled) {
        const auto next = calculateNextOccurrence(*iterator, currentEpochMillis());
        if (!next) {
            iterator->isEnabled = false;
            fl_alert("This alarm has no future occurrence. Edit its schedule first.");
        } else {
            iterator->nextOccurrence = *next;
        }
    } else {
        iterator->nextOccurrence = 0;
    }
    repository_.saveAlarm(*iterator);
    rebuildAlarmList();
}

std::optional<std::string> App::chooseSound(const std::string& currentPath) {
    isDialogOpen_ = true;
    Fl_Native_File_Chooser chooser;
    chooser.title("Choose alarm sound");
    chooser.filter("Audio files\t*.{wav,mp3}");
    if (!currentPath.empty()) chooser.preset_file(currentPath.c_str());
    const int result = chooser.show();
    isDialogOpen_ = false;
    if (result != 0) return std::nullopt;
    return std::string{chooser.filename()};
}

void App::browseSound(bool isAlarm) {
    audio_.stop();
    auto* input = isAlarm ? alarmSound_ : timerSound_;
    if (const auto selected = chooseSound(input->value())) input->value(selected->c_str());
}

void App::previewSound(bool isAlarm) {
    const std::string path = isAlarm ? alarmSound_->value() : timerSound_->value();
    if (path.empty()) {
        audio_.stop();
        return;
    }
    if (!std::filesystem::is_regular_file(path)) {
        fl_alert("The selected sound file does not exist.");
        return;
    }
    if (!audio_.play(path, false)) fl_alert("Unable to play sound: %s", audio_.lastError().c_str());
}

std::chrono::milliseconds App::stopwatchElapsed() const {
    if (!isStopwatchRunning_) return stopwatchAccumulated_;
    return stopwatchAccumulated_ +
           std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - stopwatchStartedAt_);
}

void App::toggleStopwatch() {
    if (isStopwatchRunning_) {
        stopwatchAccumulated_ = stopwatchElapsed();
        isStopwatchRunning_ = false;
        stopwatchStartPause_->label("Resume");
    } else {
        stopwatchStartedAt_ = std::chrono::steady_clock::now();
        isStopwatchRunning_ = true;
        stopwatchStartPause_->label("Pause");
    }
    updateStopwatchDisplay();
}

void App::resetStopwatch() {
    isStopwatchRunning_ = false;
    stopwatchAccumulated_ = std::chrono::milliseconds::zero();
    lastLapElapsed_ = std::chrono::milliseconds::zero();
    lapCount_ = 0;
    lapList_->clear();
    stopwatchStartPause_->label("Start");
    updateStopwatchDisplay();
}

void App::addLap() {
    if (!isStopwatchRunning_ || lapCount_ >= 1000) return;
    const auto total = stopwatchElapsed();
    const auto split = total - lastLapElapsed_;
    lastLapElapsed_ = total;
    ++lapCount_;
    const auto formatMilliseconds = [](std::chrono::milliseconds value) {
        const auto totalHundredths = value.count() / 10;
        return formatDuration(totalHundredths / 100, true, totalHundredths % 100);
    };
    std::ostringstream row;
    row << std::setw(4) << lapCount_ << "   " << formatMilliseconds(split) << "   " << formatMilliseconds(total);
    lapList_->add(row.str().c_str());
    lapList_->bottomline(lapList_->size());
}

void App::updateStopwatchDisplay() {
    const auto elapsed = stopwatchElapsed();
    const auto totalHundredths = elapsed.count() / 10;
    const auto formatted = formatDuration(totalHundredths / 100, true, totalHundredths % 100);
    stopwatchDisplay_->copy_label(formatted.substr(0, formatted.size() - 3).c_str());
    stopwatchCentiseconds_->copy_label(formatted.substr(formatted.size() - 3).c_str());
    if (isStopwatchRunning_) {
        stopwatchState_->copy_label("\xE2\x96\xB6  RUNNING");
        stopwatchState_->labelcolor(kAccent);
        stopwatchRail_->color(kAccent);
    } else if (elapsed > std::chrono::milliseconds::zero()) {
        stopwatchState_->copy_label("\xE2\x85\xA1  PAUSED");
        stopwatchState_->labelcolor(kPaused);
        stopwatchRail_->color(kPaused);
    } else {
        stopwatchState_->copy_label("\xE2\x96\xA0  READY");
        stopwatchState_->labelcolor(kCompleted);
        stopwatchRail_->color(kCompleted);
    }
    stopwatchRail_->redraw();
}

void App::changeAutoStart() {
    const bool requested = autoStart_->value() != 0;
    if (!setAutoStart(requested)) {
        autoStart_->value(!requested);
        fl_alert("Unable to update the Windows startup entry.");
    }
}

void App::changeVolume() {
    volume_ = static_cast<int>(volumeSlider_->value());
    repository_.setSetting("volume", std::to_string(volume_));
    audio_.setVolume(volume_);
}

void App::browseDefaultSound() {
    if (const auto selected = chooseSound(defaultSound_)) {
        defaultSound_ = *selected;
        defaultSoundInput_->value(defaultSound_.c_str());
        repository_.setSetting("default_sound", defaultSound_);
        repository_.setSetting("default_sound_configured", "1");
    }
}

void App::resetSchedulingData() {
    isDialogOpen_ = true;
    const char* confirmation = fl_input("Type RESET to remove all saved alarms and timers:", "");
    isDialogOpen_ = false;
    if (!confirmation || std::string{confirmation} != "RESET") return;
    audio_.stop();
    completionWindow_->hide();
    repository_.clearSchedulingData();
    timers_.clear();
    alarms_.clear();
    completions_.clear();
    closeTimerEditor();
    closeAlarmEditor();
    refreshAll();
}

void App::recoverSchedules() {
    const auto now = currentEpochMillis();
    for (auto& alarm : alarms_) {
        if (!alarm.isEnabled) continue;
        if (alarm.nextOccurrence <= 0) {
            if (const auto next = calculateNextOccurrence(alarm, now)) {
                alarm.nextOccurrence = *next;
                repository_.saveAlarm(alarm);
            }
        }
    }
    processDueItems(now);
}

void App::tick() {
    const auto now = currentEpochMillis();
    processDueItems(now);
    processCommandResults();
    if (isStopwatchRunning_) updateStopwatchDisplay();
    if (isCompletionAudioActive_ && std::chrono::steady_clock::now() - completionAudioStartedAt_ >= std::chrono::minutes(15)) {
        audio_.stop();
        isCompletionAudioActive_ = false;
    }
    const auto currentSecond = now / 1000;
    if (currentSecond != lastListRefreshSecond_) {
        lastListRefreshSecond_ = currentSecond;
        updateListCountdowns(now);
    }
    if (listsNeedRebuild_) {
        listsNeedRebuild_ = false;
        rebuildTimerList();
        rebuildAlarmList();
    }
}

void App::processDueItems(EpochMillis now) {
    for (auto& timer : timers_) {
        if (timer.state != TimerState::running || timer.deadline > now) continue;
        timer.state = TimerState::completed;
        timer.remainingSeconds = 0;
        repository_.saveTimer(timer);
        triggerCompletion(ItemType::timer, timer.id, timer.name, timer.soundPath, timer.command);
        listsNeedRebuild_ = true;
    }
    for (auto& alarm : alarms_) {
        if (!alarm.isEnabled || alarm.nextOccurrence <= 0 || alarm.nextOccurrence > now) continue;
        const auto occurrenceKey = makeOccurrenceKey(alarm.nextOccurrence);
        if (occurrenceKey != alarm.lastOccurrenceKey) {
            alarm.lastOccurrenceKey = occurrenceKey;
            triggerCompletion(ItemType::alarm, alarm.id, alarm.name, alarm.soundPath, alarm.command);
        }
        if (alarm.mode == AlarmMode::selectedWeekdays) {
            if (const auto next = calculateNextOccurrence(alarm, now + 1000)) alarm.nextOccurrence = *next;
        } else {
            alarm.isEnabled = false;
            alarm.nextOccurrence = 0;
        }
        repository_.saveAlarm(alarm);
        listsNeedRebuild_ = true;
    }
}

void App::triggerCompletion(ItemType itemType, std::int64_t itemId, const std::string& name,
                            const std::string& soundPath, const CommandConfig& command) {
    Completion completion;
    completion.itemType = itemType;
    completion.itemId = itemId;
    completion.name = name;
    completion.soundPath = soundPath;
    completion.command = command;
    completion.createdAt = currentEpochMillis();
    repository_.saveCompletion(completion);
    completions_.push_back(std::move(completion));
    processPendingCommands();
    showCurrentCompletion();
}

void App::processPendingCommands() {
    for (auto& completion : completions_) {
        if (completion.isCommandProcessed || !completion.command.isEnabled) continue;
        completion.isCommandProcessed = true;
        repository_.saveCompletion(completion);
        const auto error = commandLauncher_.launch(completion.itemType, completion.itemId, completion.command);
        if (!error.empty()) {
            if (completion.itemType == ItemType::timer) {
                const auto item = std::find_if(timers_.begin(), timers_.end(), [&completion](const Timer& timer) { return timer.id == completion.itemId; });
                if (item != timers_.end()) { item->commandError = error; repository_.saveTimer(*item); }
            } else {
                const auto item = std::find_if(alarms_.begin(), alarms_.end(), [&completion](const Alarm& alarm) { return alarm.id == completion.itemId; });
                if (item != alarms_.end()) { item->commandError = error; repository_.saveAlarm(*item); }
            }
        }
    }
}

void App::processCommandResults() {
    bool didComplete = false;
    for (const auto& result : commandLauncher_.takeCompleted()) {
        didComplete = true;
        if (result.itemType == ItemType::timer) {
            const auto item = std::find_if(timers_.begin(), timers_.end(), [&result](const Timer& timer) { return timer.id == result.itemId; });
            if (item != timers_.end()) { item->commandError = result.error; repository_.saveTimer(*item); }
        } else {
            const auto item = std::find_if(alarms_.begin(), alarms_.end(), [&result](const Alarm& alarm) { return alarm.id == result.itemId; });
            if (item != alarms_.end()) { item->commandError = result.error; repository_.saveAlarm(*item); }
        }
    }
    if (didComplete) {
        listsNeedRebuild_ = true;
        showCurrentCompletion();
    }
}

void App::showCurrentCompletion() {
    if (completions_.empty()) {
        completionWindow_->hide();
        return;
    }
    const auto& completion = completions_.front();
    completionType_->copy_label(completion.itemType == ItemType::timer ? "TIMER" : "ALARM");
    completionName_->copy_label(completion.name.c_str());
    completionQueue_->copy_label(completions_.size() > 1
                                     ? ("+" + std::to_string(completions_.size() - 1) + " queued").c_str()
                                     : "");
    std::string error;
    if (!completion.soundPath.empty() && !std::filesystem::is_regular_file(completion.soundPath)) {
        error = "Sound file is missing; this notification is silent.";
    }
    std::string commandError;
    if (completion.itemType == ItemType::timer) {
        const auto item = std::find_if(timers_.begin(), timers_.end(), [&completion](const Timer& timer) {
            return timer.id == completion.itemId;
        });
        if (item != timers_.end()) commandError = item->commandError;
    } else {
        const auto item = std::find_if(alarms_.begin(), alarms_.end(), [&completion](const Alarm& alarm) {
            return alarm.id == completion.itemId;
        });
        if (item != alarms_.end()) commandError = item->commandError;
    }
    if (!commandError.empty()) {
        if (!error.empty()) error += ' ';
        error += commandError;
    }
    completionError_->copy_label(error.empty() ? "" : ("\xE2\x96\xB2 !  " + error).c_str());
    if (error.empty()) {
        completionErrorBand_->hide();
        completionError_->hide();
    } else {
        completionErrorBand_->show();
        completionError_->show();
    }
    if (!completionWindow_->shown()) {
        centerWindow(*completionWindow_, false);
        completionWindow_->show();
        SetWindowPos(fl_xid(completionWindow_), HWND_TOPMOST, completionWindow_->x(), completionWindow_->y(),
                     completionWindow_->w(), completionWindow_->h(), SWP_NOACTIVATE | SWP_SHOWWINDOW);
        if (error.empty() && !completion.soundPath.empty()) {
            if (audio_.play(completion.soundPath, true)) {
                isCompletionAudioActive_ = true;
                completionAudioStartedAt_ = std::chrono::steady_clock::now();
            } else {
                completionError_->copy_label(("\xE2\x96\xB2 !  " + audio_.lastError()).c_str());
                completionErrorBand_->show();
                completionError_->show();
            }
        }
    }
}

void App::dismissCompletion() {
    if (completions_.empty()) return;
    audio_.stop();
    isCompletionAudioActive_ = false;
    repository_.deleteCompletion(completions_.front().id);
    completions_.erase(completions_.begin());
    completionWindow_->hide();
    showCurrentCompletion();
}

void App::removeCompletions(ItemType itemType, std::int64_t itemId) {
    const bool removesCurrent = !completions_.empty() && completions_.front().itemType == itemType &&
                                completions_.front().itemId == itemId;
    for (const auto& completion : completions_)
        if (completion.itemType == itemType && completion.itemId == itemId) repository_.deleteCompletion(completion.id);
    std::erase_if(completions_, [itemType, itemId](const Completion& completion) {
        return completion.itemType == itemType && completion.itemId == itemId;
    });
    if (removesCurrent) {
        audio_.stop();
        completionWindow_->hide();
        showCurrentCompletion();
    }
}

void App::rescheduleAfterSystemChange() {
    const auto now = currentEpochMillis();
    for (auto& alarm : alarms_) {
        if (!alarm.isEnabled) continue;
        if (const auto next = calculateNextOccurrence(alarm, now)) alarm.nextOccurrence = *next;
        else { alarm.isEnabled = false; alarm.nextOccurrence = 0; }
        repository_.saveAlarm(alarm);
    }
    rebuildAlarmList();
}

void App::show() {
    ignoreFocusLossUntil_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(750);
    centerWindow(*mainWindow_, true);
    mainWindow_->show();
    const auto window = fl_xid(mainWindow_);
    const auto style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    SetWindowLongPtrW(window, GWL_EXSTYLE, style | WS_EX_TOOLWINDOW);
    SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    ShowWindow(window, SW_SHOWNORMAL);
    SetForegroundWindow(window);
    BringWindowToTop(window);
    mainWindow_->take_focus();
    refreshAll();
}

void App::centerWindow(Fl_Window& window, bool useCursorMonitor) const {
    HMONITOR monitor = nullptr;
    if (useCursorMonitor) {
        POINT cursor{};
        GetCursorPos(&cursor);
        monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY);
    } else {
        monitor = MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY);
    }
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(monitor, &info);
    const int x = info.rcWork.left + (info.rcWork.right - info.rcWork.left - window.w()) / 2;
    const int y = info.rcWork.top + (info.rcWork.bottom - info.rcWork.top - window.h()) / 2;
    window.position(x, y);
}

void App::hideIfFocusWasLost() {
    if (!mainWindow_->shown() || isDialogOpen_) return;
    if (std::chrono::steady_clock::now() < ignoreFocusLossUntil_) return;
    const auto foreground = GetForegroundWindow();
    const auto mainHandle = fl_xid(mainWindow_);
    const auto completionHandle = completionWindow_->shown() ? fl_xid(completionWindow_) : nullptr;
    if (foreground != mainHandle && foreground != completionHandle && !IsChild(mainHandle, foreground)) mainWindow_->hide();
}

std::string App::nextEventSummary() const {
    EpochMillis next = 0;
    std::string name;
    for (const auto& timer : timers_) {
        if (timer.state == TimerState::running && (next == 0 || timer.deadline < next)) { next = timer.deadline; name = timer.name; }
    }
    for (const auto& alarm : alarms_) {
        if (alarm.isEnabled && alarm.nextOccurrence > 0 && (next == 0 || alarm.nextOccurrence < next)) {
            next = alarm.nextOccurrence;
            name = alarm.name;
        }
    }
    return next == 0 ? "No active schedules" : name + " - " + formatLocalDateTime(next);
}

void App::requestExit() {
    const bool hasActive = std::any_of(timers_.begin(), timers_.end(), [](const Timer& timer) { return timer.state == TimerState::running; }) ||
                           std::any_of(alarms_.begin(), alarms_.end(), [](const Alarm& alarm) { return alarm.isEnabled; });
    if (hasActive) {
        isDialogOpen_ = true;
        const bool accepted = fl_choice("Active alarms and timers cannot notify while TimerTool is closed.",
                                        "Cancel", "Exit", nullptr) == 1;
        isDialogOpen_ = false;
        if (!accepted) return;
    }
    audio_.stop();
    completionWindow_->hide();
    mainWindow_->hide();
    isRunning_ = false;
}

LRESULT CALLBACK trayWindowProcedure(HWND window, UINT message, WPARAM wordParameter, LPARAM longParameter) {
    if (message == kShowApplicationMessage && gApplication) {
        gApplication->show();
        return 0;
    }
    if (message == WM_TIMECHANGE && gApplication) {
        gApplication->rescheduleAfterSystemChange();
        return TRUE;
    }
    if (message == WM_POWERBROADCAST && wordParameter == PBT_APMRESUMEAUTOMATIC && gApplication) {
        gApplication->recoverAfterResume();
        return TRUE;
    }
    if (message == kTrayMessage && gApplication) {
        if (longParameter == WM_LBUTTONUP) {
            gApplication->show();
            return 0;
        }
        if (longParameter == WM_RBUTTONUP || longParameter == WM_CONTEXTMENU) {
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, kTrayOpen, L"Open TimerTool");
            const auto summary = utf8ToWide(gApplication->nextEventSummary());
            AppendMenuW(menu, MF_STRING | MF_DISABLED, 0, summary.c_str());
            AppendMenuW(menu, MF_STRING, kTraySilence, L"Silence active notification");
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, kTrayExit, L"Exit");
            POINT point{};
            GetCursorPos(&point);
            SetForegroundWindow(window);
            const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, window, nullptr);
            DestroyMenu(menu);
            if (command == kTrayOpen) gApplication->show();
            else if (command == kTraySilence) gApplication->silence();
            else if (command == kTrayExit) gApplication->requestExit();
            return 0;
        }
    }
    return DefWindowProcW(window, message, wordParameter, longParameter);
}

} // namespace
} // namespace timer_tool

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR commandLine, int) {
    using namespace timer_tool;
    HANDLE instanceMutex = CreateMutexW(nullptr, TRUE, kSingleInstanceName);
    if (!instanceMutex) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        for (int attempt = 0; attempt < 20; ++attempt) {
            if (const auto existing = FindWindowW(kTrayWindowClass, kApplicationName)) {
                PostMessageW(existing, kShowApplicationMessage, 0, 0);
                break;
            }
            Sleep(50);
        }
        CloseHandle(instanceMutex);
        return 0;
    }

    const bool isAutoStartLaunch = commandLine && std::wstring{commandLine}.find(L"--autostart") != std::wstring::npos;
    int result = 0;
    try {
        App application{isAutoStartLaunch};
        while (application.isRunning()) {
            if (application.hasVisibleWindow()) {
                Fl::wait(0.1);
                continue;
            }

            MsgWaitForMultipleObjectsEx(0, nullptr, 100, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            MSG message{};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            Fl::check();
        }
    } catch (const std::exception& error) {
        MessageBoxA(nullptr, error.what(), "TimerTool", MB_OK | MB_ICONERROR);
        result = 1;
    }
    ReleaseMutex(instanceMutex);
    CloseHandle(instanceMutex);
    return result;
}
