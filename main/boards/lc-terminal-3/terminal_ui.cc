#include "terminal_ui.h"

#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <ctime>
#include <cstdio>

#include "application.h"
#include "assets/lang_config.h"
#include "config.h"
#include "weather_service.h"

#define TAG "TerminalUi"

namespace {
const char* kWeekdays[] = {"周日", "周一", "周二", "周三", "周四", "周五", "周六"};
constexpr int kWeatherRefreshMs = 30 * 60 * 1000;
constexpr int kWeatherRetryMs = 60 * 1000;
constexpr int kAlarmPopupTimeoutUs = 60 * 1000 * 1000;
}  // namespace

void LcDisplay::SetupUI()
{
    SpiLcdDisplay::SetupUI();
    ui_.Init(this);
}

void TerminalUi::Init(Display* display)
{
    if (initialized_) {
        return;
    }
    initialized_ = true;
    display_ = display;
    alarms_.Load();

    {
        DisplayLockGuard lock(display_);
        if (!lock) {
            ESP_LOGE(TAG, "failed to lock display for init");
            return;
        }

        chat_screen_ = lv_screen_active();
        text_font_ = lv_obj_get_style_text_font(chat_screen_, LV_PART_MAIN);
        if (text_font_ == nullptr) {
            text_font_ = LV_FONT_DEFAULT;
        }

        CreateDeskScreen();
        UpdateAlarmLabel();

        // 语音界面右上角的“钟”按钮，进入桌面
        lv_obj_t* desk_btn = MakeButton(chat_screen_, "钟", DISPLAY_WIDTH - 42, 92, 36, 36,
                                        OnShowDesk);
        lv_obj_set_style_bg_opa(desk_btn, LV_OPA_60, 0);
    }

    esp_timer_create_args_t timer_args = {};
    timer_args.callback = TimerCallback;
    timer_args.arg = this;
    timer_args.name = "terminal_ui_tick";
    ESP_ERROR_CHECK(esp_timer_create(&timer_args, &timer_));
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer_, 1000 * 1000));

    xTaskCreate(WeatherTask, "lc_weather", 8192, this, 3, nullptr);
}

lv_obj_t* TerminalUi::MakeButton(lv_obj_t* parent, const char* text, int x, int y, int w,
                                 int h, lv_event_cb_t callback)
{
    lv_obj_t* button = lv_button_create(parent);
    lv_obj_set_pos(button, x, y);
    lv_obj_set_size(button, w, h);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x1B2733), 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(button, 6, 0);
    lv_obj_set_style_border_width(button, 0, 0);
    lv_obj_set_style_shadow_width(button, 0, 0);

    lv_obj_t* label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    lv_obj_set_style_text_color(label, lv_color_hex(0xE8F1F8), 0);
    lv_obj_set_style_text_font(label, text_font_, 0);

    lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, this);
    return button;
}

void TerminalUi::CreateDeskScreen()
{
    desk_screen_ = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(desk_screen_, lv_color_hex(0x0B1016), 0);
    lv_obj_set_style_bg_opa(desk_screen_, LV_OPA_COVER, 0);
    lv_obj_remove_flag(desk_screen_, LV_OBJ_FLAG_SCROLLABLE);

    time_label_ = lv_label_create(desk_screen_);
    lv_label_set_text(time_label_, "--:--");
    lv_obj_set_style_text_font(time_label_, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(time_label_, lv_color_hex(0xE8F1F8), 0);
    lv_obj_align(time_label_, LV_ALIGN_TOP_MID, 0, 0);

    date_label_ = lv_label_create(desk_screen_);
    lv_label_set_text(date_label_, "等待时间同步");
    lv_obj_set_style_text_font(date_label_, text_font_, 0);
    lv_obj_set_style_text_color(date_label_, lv_color_hex(0x8FA6B5), 0);
    lv_obj_align(date_label_, LV_ALIGN_TOP_MID, 0, 64);

    weather_label_ = lv_label_create(desk_screen_);
    lv_label_set_text(weather_label_, weather_text_.c_str());
    lv_obj_set_style_text_font(weather_label_, text_font_, 0);
    lv_obj_set_style_text_color(weather_label_, lv_color_hex(0x5FC4C9), 0);
    lv_obj_align(weather_label_, LV_ALIGN_TOP_MID, 0, 92);

    alarm_label_ = lv_label_create(desk_screen_);
    lv_label_set_text(alarm_label_, "");
    lv_obj_set_style_text_font(alarm_label_, text_font_, 0);
    lv_obj_set_style_text_color(alarm_label_, lv_color_hex(0xE8F1F8), 0);
    lv_obj_align(alarm_label_, LV_ALIGN_TOP_MID, 0, 124);

    MakeButton(desk_screen_, "<", 8, 120, 32, 30, OnPrevAlarm);
    MakeButton(desk_screen_, ">", DISPLAY_WIDTH - 40, 120, 32, 30, OnNextAlarm);

    MakeButton(desk_screen_, "时-", 6, 160, 58, 30, OnHourMinus);
    MakeButton(desk_screen_, "时+", 67, 160, 58, 30, OnHourPlus);
    MakeButton(desk_screen_, "分-", 128, 160, 58, 30, OnMinuteMinus);
    MakeButton(desk_screen_, "分+", 189, 160, 58, 30, OnMinutePlus);
    lv_obj_t* toggle = MakeButton(desk_screen_, "关", 250, 160, 58, 30, OnToggleAlarm);
    toggle_label_ = lv_obj_get_child(toggle, 0);

    MakeButton(desk_screen_, "刷新天气", 6, 202, 96, 30, OnRefreshWeather);
    MakeButton(desk_screen_, "语音", 218, 202, 96, 30, OnShowChat);
}

void TerminalUi::UpdateAlarmLabel()
{
    if (alarm_label_ == nullptr) {
        return;
    }
    const AlarmItem& item = alarms_.at(alarm_index_);
    char buffer[48];
    std::snprintf(buffer, sizeof(buffer), "闹钟 %d/%d  %02u:%02u", alarm_index_ + 1,
                  alarms_.Count(), item.hour, item.minute);
    lv_label_set_text(alarm_label_, buffer);
    if (toggle_label_ != nullptr) {
        lv_label_set_text(toggle_label_, item.enabled ? "开" : "关");
    }
}

void TerminalUi::UpdateClockLabels(const struct tm& now)
{
    if (time_label_ == nullptr || date_label_ == nullptr) {
        return;
    }

    if (now.tm_year + 1900 < 2024) {
        lv_label_set_text(time_label_, "--:--");
        lv_label_set_text(date_label_, "等待时间同步");
        return;
    }

    char time_buffer[16];
    std::snprintf(time_buffer, sizeof(time_buffer), "%02d:%02d", now.tm_hour, now.tm_min);
    lv_label_set_text(time_label_, time_buffer);

    char date_buffer[40];
    std::snprintf(date_buffer, sizeof(date_buffer), "%04d-%02d-%02d  %s",
                  now.tm_year + 1900, now.tm_mon + 1, now.tm_mday,
                  kWeekdays[now.tm_wday % 7]);
    lv_label_set_text(date_label_, date_buffer);
}

void TerminalUi::TimerCallback(void* arg)
{
    static_cast<TerminalUi*>(arg)->OnTick();
}

void TerminalUi::OnTick()
{
    if (display_ == nullptr) {
        return;
    }

    DisplayLockGuard lock(display_);
    if (!lock) {
        return;
    }

    time_t now_seconds = time(nullptr);
    struct tm now = {};
    localtime_r(&now_seconds, &now);
    UpdateClockLabels(now);

    if (alarm_popup_ != nullptr) {
        if (esp_timer_get_time() - popup_start_us_ > kAlarmPopupTimeoutUs) {
            CloseAlarmPopup();
        }
        return;
    }

    if (now.tm_year + 1900 < 2024) {
        return;
    }

    uint32_t key = static_cast<uint32_t>(now.tm_year + 1900) * 1000000u +
                   static_cast<uint32_t>(now.tm_yday) * 1440u +
                   static_cast<uint32_t>(now.tm_hour) * 60u +
                   static_cast<uint32_t>(now.tm_min);
    if (key == last_fire_key_) {
        return;
    }

    for (int i = 0; i < alarms_.Count(); ++i) {
        const AlarmItem& item = alarms_.at(i);
        if (item.enabled && item.hour == now.tm_hour && item.minute == now.tm_min) {
            last_fire_key_ = key;
            alarm_index_ = i;
            UpdateAlarmLabel();
            ShowAlarmPopup(item);
            break;
        }
    }
}

void TerminalUi::ShowAlarmPopup(const AlarmItem& item)
{
    if (alarm_popup_ != nullptr) {
        return;
    }

    if (wake_cb_) {
        wake_cb_();
    }

    alarm_popup_ = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(alarm_popup_);
    lv_obj_set_pos(alarm_popup_, 0, 0);
    lv_obj_set_size(alarm_popup_, DISPLAY_WIDTH, DISPLAY_HEIGHT);
    lv_obj_set_style_bg_color(alarm_popup_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(alarm_popup_, LV_OPA_70, 0);
    lv_obj_add_flag(alarm_popup_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(alarm_popup_, OnCloseAlarm, LV_EVENT_CLICKED, this);

    lv_obj_t* box = lv_obj_create(alarm_popup_);
    lv_obj_set_size(box, 240, 150);
    lv_obj_center(box);
    lv_obj_set_style_bg_color(box, lv_color_hex(0x16222B), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 12, 0);
    lv_obj_set_style_border_width(box, 0, 0);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* title = lv_label_create(box);
    lv_label_set_text(title, "闹钟");
    lv_obj_set_style_text_font(title, text_font_, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0x8FA6B5), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 10);

    lv_obj_t* alarm_time = lv_label_create(box);
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%02u:%02u", item.hour, item.minute);
    lv_label_set_text(alarm_time, buffer);
    lv_obj_set_style_text_font(alarm_time, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(alarm_time, lv_color_hex(0xE8F1F8), 0);
    lv_obj_align(alarm_time, LV_ALIGN_CENTER, 0, -6);

    lv_obj_t* hint = lv_label_create(box);
    lv_label_set_text(hint, "轻触关闭");
    lv_obj_set_style_text_font(hint, text_font_, 0);
    lv_obj_set_style_text_color(hint, lv_color_hex(0x5FC4C9), 0);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -10);

    popup_start_us_ = esp_timer_get_time();

    auto& app = Application::GetInstance();
    app.Schedule([]() {
        Application::GetInstance().PlaySound(Lang::Sounds::OGG_POPUP);
    });
}

void TerminalUi::CloseAlarmPopup()
{
    if (alarm_popup_ != nullptr) {
        lv_obj_delete(alarm_popup_);
        alarm_popup_ = nullptr;
    }
}

void TerminalUi::RefreshWeather()
{
    WeatherService service;
    WeatherInfo info = service.Fetch();

    std::string text;
    if (info.valid) {
        text = info.city + "  " + info.temperature + "°C  " + info.text;
    } else if (!info.text.empty()) {
        text = info.text;
    } else {
        text = "天气获取失败";
    }

    DisplayLockGuard lock(display_);
    if (lock) {
        weather_text_ = text;
        if (weather_label_ != nullptr) {
            lv_label_set_text(weather_label_, weather_text_.c_str());
        }
    }
}

void TerminalUi::WeatherTask(void* arg)
{
    auto* self = static_cast<TerminalUi*>(arg);
    vTaskDelay(pdMS_TO_TICKS(8000));

    while (true) {
        WeatherService service;
        WeatherInfo info = service.Fetch();

        std::string text;
        if (info.valid) {
            text = info.city + "  " + info.temperature + "°C  " + info.text;
        } else if (!info.text.empty()) {
            text = info.text;
        } else {
            text = "天气获取失败";
        }

        bool ok = info.valid;
        {
            DisplayLockGuard lock(self->display_);
            if (lock) {
                self->weather_text_ = text;
                if (self->weather_label_ != nullptr) {
                    lv_label_set_text(self->weather_label_, self->weather_text_.c_str());
                }
            }
        }

        vTaskDelay(pdMS_TO_TICKS(ok ? kWeatherRefreshMs : kWeatherRetryMs));
    }
}

void TerminalUi::OnPrevAlarm(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    self->alarm_index_ = (self->alarm_index_ + self->alarms_.Count() - 1) %
                         self->alarms_.Count();
    self->UpdateAlarmLabel();
}

void TerminalUi::OnNextAlarm(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    self->alarm_index_ = (self->alarm_index_ + 1) % self->alarms_.Count();
    self->UpdateAlarmLabel();
}

void TerminalUi::OnHourMinus(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    AlarmItem& item = self->alarms_.at(self->alarm_index_);
    item.hour = (item.hour + 23) % 24;
    self->alarms_.Save();
    self->UpdateAlarmLabel();
}

void TerminalUi::OnHourPlus(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    AlarmItem& item = self->alarms_.at(self->alarm_index_);
    item.hour = (item.hour + 1) % 24;
    self->alarms_.Save();
    self->UpdateAlarmLabel();
}

void TerminalUi::OnMinuteMinus(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    AlarmItem& item = self->alarms_.at(self->alarm_index_);
    item.minute = (item.minute + 59) % 60;
    self->alarms_.Save();
    self->UpdateAlarmLabel();
}

void TerminalUi::OnMinutePlus(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    AlarmItem& item = self->alarms_.at(self->alarm_index_);
    item.minute = (item.minute + 1) % 60;
    self->alarms_.Save();
    self->UpdateAlarmLabel();
}

void TerminalUi::OnToggleAlarm(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    AlarmItem& item = self->alarms_.at(self->alarm_index_);
    item.enabled = item.enabled ? 0 : 1;
    self->alarms_.Save();
    self->UpdateAlarmLabel();
}

void TerminalUi::OnShowDesk(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    if (self->desk_screen_ != nullptr) {
        self->UpdateAlarmLabel();
        lv_screen_load(self->desk_screen_);
    }
}

void TerminalUi::OnShowChat(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    if (self->chat_screen_ != nullptr) {
        lv_screen_load(self->chat_screen_);
    }
}

void TerminalUi::OnRefreshWeather(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    if (self->weather_label_ != nullptr) {
        lv_label_set_text(self->weather_label_, "正在更新天气...");
    }
    xTaskCreate([](void* arg) {
        static_cast<TerminalUi*>(arg)->RefreshWeather();
        vTaskDelete(nullptr);
    }, "lc_weather_once", 8192, self, 3, nullptr);
}

void TerminalUi::OnCloseAlarm(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    self->CloseAlarmPopup();
}
