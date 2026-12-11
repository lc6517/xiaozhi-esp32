#ifndef LC_TERMINAL_UI_H
#define LC_TERMINAL_UI_H

#include <esp_timer.h>
#include <lvgl.h>
#include <cJSON.h>

#include <ctime>
#include <functional>
#include <string>

#include "alarm_store.h"
#include "display/lcd_display.h"

class TerminalUi {
public:
    void Init(Display* display);
    void SetWakeCallback(std::function<void()> cb) { wake_cb_ = std::move(cb); }
    void SetTimeCallback(std::function<bool(const struct tm&)> cb) { time_cb_ = std::move(cb); }

    // MCP 工具入口（在 Application 主任务调用，内部自行获取显示锁）
    bool SetAlarmFromTool(int index, int hour, int minute, bool enabled);
    cJSON* GetAlarmsJson();

private:
    static void TimerCallback(lv_timer_t* timer);
    static void WeatherTask(void* arg);
    static void OnPrevAlarm(lv_event_t* event);
    static void OnNextAlarm(lv_event_t* event);
    static void OnHourMinus(lv_event_t* event);
    static void OnHourPlus(lv_event_t* event);
    static void OnMinuteMinus(lv_event_t* event);
    static void OnMinutePlus(lv_event_t* event);
    static void OnToggleAlarm(lv_event_t* event);
    static void OnShowDesk(lv_event_t* event);
    static void OnShowChat(lv_event_t* event);
    static void OnRefreshWeather(lv_event_t* event);
    static void OnCloseAlarm(lv_event_t* event);
    static void OnShowForecast(lv_event_t* event);
    static void OnForecastBack(lv_event_t* event);
    static void OnShowSettings(lv_event_t* event);
    static void OnSettingsBack(lv_event_t* event);
    static void OnBrightnessChanged(lv_event_t* event);
    static void OnVolumeChanged(lv_event_t* event);
    static void OnTimeHourMinus(lv_event_t* event);
    static void OnTimeHourPlus(lv_event_t* event);
    static void OnTimeMinuteMinus(lv_event_t* event);
    static void OnTimeMinutePlus(lv_event_t* event);
    static void OnApplyTime(lv_event_t* event);
    static void OnShowMusic(lv_event_t* event);
    static void OnMusicPrev(lv_event_t* event);
    static void OnMusicToggle(lv_event_t* event);
    static void OnMusicNext(lv_event_t* event);
    static void OnMusicStop(lv_event_t* event);
    static void OnVolumeDown(lv_event_t* event);
    static void OnVolumeUp(lv_event_t* event);
    static void OnMusicBack(lv_event_t* event);
    static void OnShowGame(lv_event_t* event);
    static void OnGameMenuBack(lv_event_t* event);
    static void OnStart2048(lv_event_t* event);
    static void OnStartYang(lv_event_t* event);
    static void OnStartMatch3(lv_event_t* event);
    static void OnStartPvz(lv_event_t* event);

    void CreateDeskScreen();
    void CreateMusicScreen();
    void CreateForecastScreen();
    void CreateSettingsScreen();
    void CreateGameScreen();
    void StartGame(void (*starter)(lv_obj_t*, std::function<void()>));
    void UpdateSettingsLabels();
    lv_obj_t* MakeButton(lv_obj_t* parent, const char* text, int x, int y, int w, int h,
                         lv_event_cb_t callback);
    void OnTick();
    void UpdateMusicLabels();
    void ApplyWeather(const struct WeatherInfo& info);
    void RefreshWeather();
    void UpdateClockLabels(const struct tm& now);
    void UpdateAlarmLabel();
    void ShowAlarmPopup(const AlarmItem& item);
    void CloseAlarmPopup();

    Display* display_ = nullptr;
    bool initialized_ = false;

    lv_obj_t* chat_screen_ = nullptr;
    lv_obj_t* desk_screen_ = nullptr;
    lv_obj_t* date_label_ = nullptr;
    lv_obj_t* weather_label_ = nullptr;
    lv_obj_t* alarm_label_ = nullptr;
    lv_obj_t* toggle_label_ = nullptr;
    lv_obj_t* alarm_popup_ = nullptr;

    lv_obj_t* music_screen_ = nullptr;
    lv_obj_t* music_title_label_ = nullptr;
    lv_obj_t* music_toggle_label_ = nullptr;
    lv_obj_t* music_volume_label_ = nullptr;

    lv_obj_t* forecast_screen_ = nullptr;
    lv_obj_t* forecast_now_label_ = nullptr;
    lv_obj_t* forecast_labels_[3] = {nullptr, nullptr, nullptr};
    std::string forecast_rows_[3];

    lv_obj_t* settings_screen_ = nullptr;
    lv_obj_t* game_screen_ = nullptr;
    lv_obj_t* game_play_screen_ = nullptr;
    lv_obj_t* brightness_slider_ = nullptr;
    lv_obj_t* brightness_label_ = nullptr;
    lv_obj_t* volume_slider_ = nullptr;
    lv_obj_t* volume_label_ = nullptr;
    lv_obj_t* manual_time_label_ = nullptr;
    struct tm manual_time_ = {};
    std::function<bool(const struct tm&)> time_cb_;

    const lv_font_t* text_font_ = nullptr;
    AlarmStore alarms_;
    int alarm_index_ = 0;
    uint32_t last_fire_key_ = 0;
    int64_t popup_start_us_ = 0;

    lv_timer_t* timer_ = nullptr;
    std::string weather_text_ = "天气加载中...";
    std::function<void()> wake_cb_;
};

class LcDisplay : public SpiLcdDisplay {
public:
    LcDisplay(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_handle_t panel, int width,
              int height, int offset_x, int offset_y, bool mirror_x, bool mirror_y,
              bool swap_xy)
        : SpiLcdDisplay(panel_io, panel, width, height, offset_x, offset_y, mirror_x,
                        mirror_y, swap_xy) {}

    void SetupUI() override;
    TerminalUi& ui() { return ui_; }

private:
    TerminalUi ui_;
};

#endif  // LC_TERMINAL_UI_H
