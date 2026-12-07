#ifndef LC_TERMINAL_UI_H
#define LC_TERMINAL_UI_H

#include <esp_timer.h>
#include <lvgl.h>

#include <functional>
#include <string>

#include "alarm_store.h"
#include "display/lcd_display.h"

class TerminalUi {
public:
    void Init(Display* display);
    void SetWakeCallback(std::function<void()> cb) { wake_cb_ = std::move(cb); }

private:
    static void TimerCallback(void* arg);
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

    void CreateDeskScreen();
    lv_obj_t* MakeButton(lv_obj_t* parent, const char* text, int x, int y, int w, int h,
                         lv_event_cb_t callback);
    void OnTick();
    void RefreshWeather();
    void UpdateClockLabels(const struct tm& now);
    void UpdateAlarmLabel();
    void ShowAlarmPopup(const AlarmItem& item);
    void CloseAlarmPopup();

    Display* display_ = nullptr;
    bool initialized_ = false;

    lv_obj_t* chat_screen_ = nullptr;
    lv_obj_t* desk_screen_ = nullptr;
    lv_obj_t* time_label_ = nullptr;
    lv_obj_t* date_label_ = nullptr;
    lv_obj_t* weather_label_ = nullptr;
    lv_obj_t* alarm_label_ = nullptr;
    lv_obj_t* toggle_label_ = nullptr;
    lv_obj_t* alarm_popup_ = nullptr;

    const lv_font_t* text_font_ = nullptr;
    AlarmStore alarms_;
    int alarm_index_ = 0;
    uint32_t last_fire_key_ = 0;
    int64_t popup_start_us_ = 0;

    esp_timer_handle_t timer_ = nullptr;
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
