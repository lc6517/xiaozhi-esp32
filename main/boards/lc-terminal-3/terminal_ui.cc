#include "terminal_ui.h"

#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <sys/time.h>

#include <ctime>
#include <cstdio>

#include "application.h"
#include "assets/lang_config.h"
#include "audio_codec.h"
#include "board.h"
#include "config.h"
#include "flip_clock.h"
#include "game_2048.h"
#include "game_match3.h"
#include "game_pvz.h"
#include "game_utils.h"
#include "game_yang.h"
#include "music_player.h"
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
        game_utils::SetTextFont(text_font_);

        CreateDeskScreen();
        CreateMusicScreen();
        CreateForecastScreen();
        CreateSettingsScreen();
        CreateGameScreen();
        UpdateAlarmLabel();
        UpdateMusicLabels();

        // 语音界面右上角的“钟”按钮，进入桌面
        lv_obj_t* desk_btn = MakeButton(chat_screen_, "钟", DISPLAY_WIDTH - 42, 92, 36, 36,
                                        OnShowDesk);
        lv_obj_set_style_bg_opa(desk_btn, LV_OPA_60, 0);

        // 使用 lv_timer 而非 esp_timer：lv_timer 回调运行在 LVGL 任务上下文中
        // （与同板卡 flip_clock / game_pvz 一致），避免 esp_timer 高优先级回调
        // 长时间持有显示锁并直接操作 LVGL，阻塞所有其他 esp_timer 回调。
        timer_ = lv_timer_create(TimerCallback, 1000, this);
        if (timer_ == nullptr) {
            ESP_LOGE(TAG, "failed to create ui tick timer");
        }
    }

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

    // 顶部翻页时钟（HH:MM:SS + 倒影），占用 0~86px
    LcFlipClockInit(desk_screen_);

    date_label_ = lv_label_create(desk_screen_);
    lv_label_set_text(date_label_, "等待时间同步");
    lv_obj_set_style_text_font(date_label_, text_font_, 0);
    lv_obj_set_style_text_color(date_label_, lv_color_hex(0x8FA6B5), 0);
    lv_obj_align(date_label_, LV_ALIGN_TOP_MID, 0, 82);

    weather_label_ = lv_label_create(desk_screen_);
    lv_label_set_text(weather_label_, weather_text_.c_str());
    lv_obj_set_style_text_font(weather_label_, text_font_, 0);
    lv_obj_set_style_text_color(weather_label_, lv_color_hex(0x5FC4C9), 0);
    lv_obj_align(weather_label_, LV_ALIGN_TOP_MID, 0, 110);

    alarm_label_ = lv_label_create(desk_screen_);
    lv_label_set_text(alarm_label_, "");
    lv_obj_set_style_text_font(alarm_label_, text_font_, 0);
    lv_obj_set_style_text_color(alarm_label_, lv_color_hex(0xE8F1F8), 0);
    lv_obj_align(alarm_label_, LV_ALIGN_TOP_MID, 0, 138);

    MakeButton(desk_screen_, "<", 8, 136, 32, 30, OnPrevAlarm);
    MakeButton(desk_screen_, ">", DISPLAY_WIDTH - 40, 136, 32, 30, OnNextAlarm);

    MakeButton(desk_screen_, "时-", 6, 170, 58, 30, OnHourMinus);
    MakeButton(desk_screen_, "时+", 67, 170, 58, 30, OnHourPlus);
    MakeButton(desk_screen_, "分-", 128, 170, 58, 30, OnMinuteMinus);
    MakeButton(desk_screen_, "分+", 189, 170, 58, 30, OnMinutePlus);
    lv_obj_t* toggle = MakeButton(desk_screen_, "关", 250, 170, 58, 30, OnToggleAlarm);
    toggle_label_ = lv_obj_get_child(toggle, 0);

    MakeButton(desk_screen_, "天气", 5, 204, 58, 30, OnShowForecast);
    MakeButton(desk_screen_, "音乐", 67, 204, 58, 30, OnShowMusic);
    MakeButton(desk_screen_, "语音", 129, 204, 58, 30, OnShowChat);
    MakeButton(desk_screen_, "游戏", 191, 204, 58, 30, OnShowGame);
    MakeButton(desk_screen_, "设置", 253, 204, 58, 30, OnShowSettings);
}

void TerminalUi::CreateForecastScreen()
{
    forecast_screen_ = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(forecast_screen_, lv_color_hex(0x0B1016), 0);
    lv_obj_set_style_bg_opa(forecast_screen_, LV_OPA_COVER, 0);
    lv_obj_remove_flag(forecast_screen_, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* header = lv_label_create(forecast_screen_);
    lv_label_set_text(header, "三天天气预报");
    lv_obj_set_style_text_font(header, text_font_, 0);
    lv_obj_set_style_text_color(header, lv_color_hex(0x8FA6B5), 0);
    lv_obj_align(header, LV_ALIGN_TOP_MID, 0, 8);

    forecast_now_label_ = lv_label_create(forecast_screen_);
    lv_label_set_text(forecast_now_label_, weather_text_.c_str());
    lv_obj_set_style_text_font(forecast_now_label_, text_font_, 0);
    lv_obj_set_style_text_color(forecast_now_label_, lv_color_hex(0x5FC4C9), 0);
    lv_obj_align(forecast_now_label_, LV_ALIGN_TOP_MID, 0, 38);

    for (int i = 0; i < 3; ++i) {
        forecast_labels_[i] = lv_label_create(forecast_screen_);
        lv_label_set_text(forecast_labels_[i], forecast_rows_[i].c_str());
        lv_obj_set_style_text_font(forecast_labels_[i], text_font_, 0);
        lv_obj_set_style_text_color(forecast_labels_[i], lv_color_hex(0xE8F1F8), 0);
        lv_obj_set_width(forecast_labels_[i], DISPLAY_WIDTH - 16);
        lv_obj_set_style_text_align(forecast_labels_[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(forecast_labels_[i], LV_ALIGN_TOP_MID, 0, 76 + i * 32);
    }

    MakeButton(forecast_screen_, "刷新", 8, 196, 96, 36, OnRefreshWeather);
    MakeButton(forecast_screen_, "返回", DISPLAY_WIDTH - 104, 196, 96, 36, OnForecastBack);
}

void TerminalUi::CreateSettingsScreen()
{
    settings_screen_ = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(settings_screen_, lv_color_hex(0x0B1016), 0);
    lv_obj_set_style_bg_opa(settings_screen_, LV_OPA_COVER, 0);
    lv_obj_remove_flag(settings_screen_, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* header = lv_label_create(settings_screen_);
    lv_label_set_text(header, "设置");
    lv_obj_set_style_text_font(header, text_font_, 0);
    lv_obj_set_style_text_color(header, lv_color_hex(0x8FA6B5), 0);
    lv_obj_align(header, LV_ALIGN_TOP_MID, 0, 8);

    // 亮度
    lv_obj_t* light_text = lv_label_create(settings_screen_);
    lv_label_set_text(light_text, "亮度");
    lv_obj_set_style_text_font(light_text, text_font_, 0);
    lv_obj_set_style_text_color(light_text, lv_color_hex(0xE8F1F8), 0);
    lv_obj_set_pos(light_text, 8, 46);

    brightness_slider_ = lv_slider_create(settings_screen_);
    lv_obj_set_pos(brightness_slider_, 64, 50);
    lv_obj_set_size(brightness_slider_, 180, 16);
    lv_slider_set_range(brightness_slider_, 0, 100);
    lv_obj_set_style_bg_color(brightness_slider_, lv_color_hex(0x5FC4C9), LV_PART_INDICATOR);
    lv_obj_add_event_cb(brightness_slider_, OnBrightnessChanged, LV_EVENT_VALUE_CHANGED, this);
    lv_obj_add_event_cb(brightness_slider_, OnBrightnessChanged, LV_EVENT_RELEASED, this);

    brightness_label_ = lv_label_create(settings_screen_);
    lv_label_set_text(brightness_label_, "70%");
    lv_obj_set_style_text_font(brightness_label_, text_font_, 0);
    lv_obj_set_style_text_color(brightness_label_, lv_color_hex(0x8FA6B5), 0);
    lv_obj_set_pos(brightness_label_, 252, 46);

    // 音量
    lv_obj_t* volume_text = lv_label_create(settings_screen_);
    lv_label_set_text(volume_text, "音量");
    lv_obj_set_style_text_font(volume_text, text_font_, 0);
    lv_obj_set_style_text_color(volume_text, lv_color_hex(0xE8F1F8), 0);
    lv_obj_set_pos(volume_text, 8, 86);

    volume_slider_ = lv_slider_create(settings_screen_);
    lv_obj_set_pos(volume_slider_, 64, 90);
    lv_obj_set_size(volume_slider_, 180, 16);
    lv_slider_set_range(volume_slider_, 0, 100);
    lv_obj_set_style_bg_color(volume_slider_, lv_color_hex(0x5FC4C9), LV_PART_INDICATOR);
    lv_obj_add_event_cb(volume_slider_, OnVolumeChanged, LV_EVENT_VALUE_CHANGED, this);

    volume_label_ = lv_label_create(settings_screen_);
    lv_label_set_text(volume_label_, "70%");
    lv_obj_set_style_text_font(volume_label_, text_font_, 0);
    lv_obj_set_style_text_color(volume_label_, lv_color_hex(0x8FA6B5), 0);
    lv_obj_set_pos(volume_label_, 252, 86);

    // 手动时间
    lv_obj_t* time_text = lv_label_create(settings_screen_);
    lv_label_set_text(time_text, "时间");
    lv_obj_set_style_text_font(time_text, text_font_, 0);
    lv_obj_set_style_text_color(time_text, lv_color_hex(0xE8F1F8), 0);
    lv_obj_set_pos(time_text, 8, 126);

    manual_time_label_ = lv_label_create(settings_screen_);
    lv_label_set_text(manual_time_label_, "--:--");
    lv_obj_set_style_text_font(manual_time_label_, text_font_, 0);
    lv_obj_set_style_text_color(manual_time_label_, lv_color_hex(0x5FC4C9), 0);
    lv_obj_set_pos(manual_time_label_, 64, 126);

    MakeButton(settings_screen_, "时-", 8, 160, 66, 32, OnTimeHourMinus);
    MakeButton(settings_screen_, "时+", 80, 160, 66, 32, OnTimeHourPlus);
    MakeButton(settings_screen_, "分-", 152, 160, 66, 32, OnTimeMinuteMinus);
    MakeButton(settings_screen_, "分+", 224, 160, 66, 32, OnTimeMinutePlus);

    MakeButton(settings_screen_, "应用时间", 112, 200, 96, 32, OnApplyTime);
    MakeButton(settings_screen_, "返回", DISPLAY_WIDTH - 56, 6, 50, 30, OnSettingsBack);
}

void TerminalUi::CreateGameScreen()
{
    game_screen_ = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(game_screen_, lv_color_hex(0x0B1016), 0);
    lv_obj_set_style_bg_opa(game_screen_, LV_OPA_COVER, 0);
    lv_obj_remove_flag(game_screen_, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* header = lv_label_create(game_screen_);
    lv_label_set_text(header, "游戏");
    lv_obj_set_style_text_font(header, text_font_, 0);
    lv_obj_set_style_text_color(header, lv_color_hex(0x8FA6B5), 0);
    lv_obj_align(header, LV_ALIGN_TOP_MID, 0, 8);

    MakeButton(game_screen_, "2048", 40, 70, 120, 56, OnStart2048);
    MakeButton(game_screen_, "羊了个羊", 160, 70, 120, 56, OnStartYang);
    MakeButton(game_screen_, "消消乐", 40, 140, 120, 56, OnStartMatch3);
    MakeButton(game_screen_, "植物僵尸", 160, 140, 120, 56, OnStartPvz);
    MakeButton(game_screen_, "返回", DISPLAY_WIDTH - 56, 6, 50, 30, OnGameMenuBack);

    // 游戏宿主屏：空屏，启动某游戏时先 clean 再由游戏填充
    game_play_screen_ = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(game_play_screen_, lv_color_hex(0x0B1016), 0);
    lv_obj_set_style_bg_opa(game_play_screen_, LV_OPA_COVER, 0);
    lv_obj_remove_flag(game_play_screen_, LV_OBJ_FLAG_SCROLLABLE);
}

void TerminalUi::StartGame(void (*starter)(lv_obj_t*, std::function<void()>))
{
    if (game_play_screen_ == nullptr) {
        return;
    }
    lv_obj_clean(game_play_screen_);
    starter(game_play_screen_, [this]() {
        if (game_screen_ != nullptr) {
            lv_screen_load(game_screen_);
        }
    });
    lv_screen_load(game_play_screen_);
}

void TerminalUi::UpdateSettingsLabels()
{
    if (brightness_label_ != nullptr && brightness_slider_ != nullptr) {
        char buffer[8];
        std::snprintf(buffer, sizeof(buffer), "%d%%",
                      static_cast<int>(lv_slider_get_value(brightness_slider_)));
        lv_label_set_text(brightness_label_, buffer);
    }
    if (volume_label_ != nullptr && volume_slider_ != nullptr) {
        char buffer[8];
        std::snprintf(buffer, sizeof(buffer), "%d%%",
                      static_cast<int>(lv_slider_get_value(volume_slider_)));
        lv_label_set_text(volume_label_, buffer);
    }
    if (manual_time_label_ != nullptr) {
        char buffer[16];
        std::snprintf(buffer, sizeof(buffer), "%02d:%02d", manual_time_.tm_hour,
                      manual_time_.tm_min);
        lv_label_set_text(manual_time_label_, buffer);
    }
}

void TerminalUi::CreateMusicScreen()
{
    music_screen_ = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(music_screen_, lv_color_hex(0x0B1016), 0);
    lv_obj_set_style_bg_opa(music_screen_, LV_OPA_COVER, 0);
    lv_obj_remove_flag(music_screen_, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* header = lv_label_create(music_screen_);
    lv_label_set_text(header, "音乐播放");
    lv_obj_set_style_text_font(header, text_font_, 0);
    lv_obj_set_style_text_color(header, lv_color_hex(0x8FA6B5), 0);
    lv_obj_align(header, LV_ALIGN_TOP_MID, 0, 10);

    music_title_label_ = lv_label_create(music_screen_);
    lv_label_set_text(music_title_label_, "未播放");
    lv_obj_set_style_text_font(music_title_label_, text_font_, 0);
    lv_obj_set_style_text_color(music_title_label_, lv_color_hex(0x5FC4C9), 0);
    lv_obj_set_width(music_title_label_, 280);
    lv_obj_set_style_text_align(music_title_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(music_title_label_, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_align(music_title_label_, LV_ALIGN_TOP_MID, 0, 44);

    MakeButton(music_screen_, "上一首", 8, 92, 72, 42, OnMusicPrev);
    lv_obj_t* toggle = MakeButton(music_screen_, "播放", 84, 92, 72, 42, OnMusicToggle);
    music_toggle_label_ = lv_obj_get_child(toggle, 0);
    MakeButton(music_screen_, "下一首", 160, 92, 72, 42, OnMusicNext);
    MakeButton(music_screen_, "停止", 236, 92, 72, 42, OnMusicStop);

    MakeButton(music_screen_, "音量-", 8, 156, 72, 42, OnVolumeDown);
    MakeButton(music_screen_, "音量+", 84, 156, 72, 42, OnVolumeUp);
    MakeButton(music_screen_, "返回", 236, 156, 72, 42, OnMusicBack);

    music_volume_label_ = lv_label_create(music_screen_);
    lv_label_set_text(music_volume_label_, "0%");
    lv_obj_set_style_text_font(music_volume_label_, text_font_, 0);
    lv_obj_set_style_text_color(music_volume_label_, lv_color_hex(0xE8F1F8), 0);
    lv_obj_set_size(music_volume_label_, 72, 42);
    lv_obj_set_style_text_align(music_volume_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(music_volume_label_, LV_ALIGN_TOP_LEFT, 160, 166);
}

void TerminalUi::UpdateMusicLabels()
{
    auto& player = MusicPlayer::GetInstance();
    if (music_title_label_ != nullptr) {
        if (!player.available()) {
            lv_label_set_text(music_title_label_, "未检测到音乐文件");
        } else {
            std::string title = player.CurrentTitle();
            lv_label_set_text(music_title_label_, title.empty() ? "未播放" : title.c_str());
        }
    }
    if (music_volume_label_ != nullptr) {
        char buffer[16];
        std::snprintf(buffer, sizeof(buffer), "%d%%", player.Volume());
        lv_label_set_text(music_volume_label_, buffer);
    }
    if (music_toggle_label_ != nullptr) {
        const char* text = "播放";
        if (player.IsPaused()) {
            text = "继续";
        } else if (player.IsPlaying()) {
            text = "暂停";
        }
        lv_label_set_text(music_toggle_label_, text);
    }
}

bool TerminalUi::SetAlarmFromTool(int index, int hour, int minute, bool enabled)
{
    if (!initialized_ || display_ == nullptr) {
        return false;
    }
    // 工具回调运行在 Application 主任务，需自行获取显示锁后再访问 alarms_ 与 LVGL 对象
    DisplayLockGuard lock(display_);
    if (!lock) {
        return false;
    }
    if (!alarms_.SetAlarm(index, static_cast<uint8_t>(hour),
                          static_cast<uint8_t>(minute), enabled)) {
        return false;
    }
    UpdateAlarmLabel();
    return true;
}

cJSON* TerminalUi::GetAlarmsJson()
{
    DisplayLockGuard lock(display_);
    if (!lock) {
        return nullptr;
    }
    cJSON* root = cJSON_CreateArray();
    if (root == nullptr) {
        return nullptr;
    }
    for (int i = 0; i < alarms_.Count(); ++i) {
        const AlarmItem& item = alarms_.at(i);
        cJSON* entry = cJSON_CreateObject();
        if (entry == nullptr) {
            cJSON_Delete(root);
            return nullptr;
        }
        cJSON_AddNumberToObject(entry, "index", i + 1);
        cJSON_AddNumberToObject(entry, "hour", item.hour);
        cJSON_AddNumberToObject(entry, "minute", item.minute);
        cJSON_AddBoolToObject(entry, "enabled", item.enabled != 0);
        cJSON_AddItemToArray(root, entry);
    }
    return root;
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
    if (date_label_ == nullptr) {
        return;
    }

    if (now.tm_year + 1900 < 2024) {
        lv_label_set_text(date_label_, "等待时间同步");
        return;
    }

    char date_buffer[40];
    std::snprintf(date_buffer, sizeof(date_buffer), "%04d-%02d-%02d  %s",
                  now.tm_year + 1900, now.tm_mon + 1, now.tm_mday,
                  kWeekdays[now.tm_wday % 7]);
    lv_label_set_text(date_label_, date_buffer);
}

void TerminalUi::TimerCallback(lv_timer_t* timer)
{
    static_cast<TerminalUi*>(lv_timer_get_user_data(timer))->OnTick();
}

void TerminalUi::OnTick()
{
    // lv_timer 回调在 LVGL 任务上下文中执行，LVGL 锁已由框架持有，
    // 直接操作 LVGL 对象即可，无需（也不应）在此再次获取显示锁。
    if (display_ == nullptr) {
        return;
    }

    time_t now_seconds = time(nullptr);
    struct tm now = {};
    localtime_r(&now_seconds, &now);
    UpdateClockLabels(now);

    if (music_screen_ != nullptr && lv_screen_active() == music_screen_) {
        UpdateMusicLabels();
    }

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

    // 优先播放自定义铃声 /sdcard/ringtones/alarmN.mp3（N 为闹钟序号 1..8），
    // 文件不存在或 SD 卡未挂载时回退到内置提示音。
    int ringtone = alarm_index_ + 1;
    auto& app = Application::GetInstance();
    app.Schedule([ringtone]() {
        char path[64];
        std::snprintf(path, sizeof(path), "%s/alarm%d.mp3", SD_RINGTONE_DIR, ringtone);
        if (!MusicPlayer::GetInstance().PlayFileIfExists(path)) {
            Application::GetInstance().PlaySound(Lang::Sounds::OGG_POPUP);
        }
    });
}

void TerminalUi::CloseAlarmPopup()
{
    if (alarm_popup_ != nullptr) {
        lv_obj_delete(alarm_popup_);
        alarm_popup_ = nullptr;
    }
    MusicPlayer::GetInstance().Stop();
}

void TerminalUi::ApplyWeather(const WeatherInfo& info)
{
    std::string text;
    if (info.valid) {
        text = info.city + "  " + info.temperature + "°C  " + info.text;
    } else if (!info.text.empty()) {
        text = info.text;
    } else {
        text = "天气获取失败";
    }

    static const char* kDays[3] = {"今天", "明天", "后天"};
    std::string rows[3];
    for (int i = 0; i < 3; ++i) {
        if (i < static_cast<int>(info.daily.size())) {
            rows[i] = std::string(kDays[i]) + "  " + info.daily[i].text_day + "  " +
                      info.daily[i].low + "~" + info.daily[i].high + "°C  降水" +
                      info.daily[i].precip;
        } else {
            rows[i] = std::string(kDays[i]) + "  --";
        }
    }

    DisplayLockGuard lock(display_);
    if (!lock) {
        return;
    }

    weather_text_ = text;
    if (weather_label_ != nullptr) {
        lv_label_set_text(weather_label_, weather_text_.c_str());
    }
    if (forecast_now_label_ != nullptr) {
        lv_label_set_text(forecast_now_label_, weather_text_.c_str());
    }
    for (int i = 0; i < 3; ++i) {
        forecast_rows_[i] = rows[i];
        if (forecast_labels_[i] != nullptr) {
            lv_label_set_text(forecast_labels_[i], forecast_rows_[i].c_str());
        }
    }
}

void TerminalUi::RefreshWeather()
{
    WeatherService service;
    ApplyWeather(service.Fetch());
}

void TerminalUi::WeatherTask(void* arg)
{
    auto* self = static_cast<TerminalUi*>(arg);
    vTaskDelay(pdMS_TO_TICKS(8000));

    while (true) {
        WeatherService service;
        WeatherInfo info = service.Fetch();
        bool ok = info.valid;
        self->ApplyWeather(info);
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
    if (self->forecast_now_label_ != nullptr) {
        lv_label_set_text(self->forecast_now_label_, "正在更新天气...");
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

void TerminalUi::OnShowMusic(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    if (self->music_screen_ != nullptr) {
        self->UpdateMusicLabels();
        lv_screen_load(self->music_screen_);
    }
}

void TerminalUi::OnMusicPrev(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    MusicPlayer::GetInstance().Previous();
    self->UpdateMusicLabels();
}

void TerminalUi::OnMusicToggle(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    MusicPlayer::GetInstance().TogglePlayPause();
    self->UpdateMusicLabels();
}

void TerminalUi::OnMusicNext(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    MusicPlayer::GetInstance().Next();
    self->UpdateMusicLabels();
}

void TerminalUi::OnMusicStop(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    MusicPlayer::GetInstance().Stop();
    self->UpdateMusicLabels();
}

void TerminalUi::OnVolumeDown(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    MusicPlayer::GetInstance().VolumeDown();
    self->UpdateMusicLabels();
}

void TerminalUi::OnVolumeUp(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    MusicPlayer::GetInstance().VolumeUp();
    self->UpdateMusicLabels();
}

void TerminalUi::OnMusicBack(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    if (self->desk_screen_ != nullptr) {
        lv_screen_load(self->desk_screen_);
    }
}

void TerminalUi::OnShowForecast(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    if (self->forecast_screen_ != nullptr) {
        lv_screen_load(self->forecast_screen_);
    }
}

void TerminalUi::OnForecastBack(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    if (self->desk_screen_ != nullptr) {
        lv_screen_load(self->desk_screen_);
    }
}

void TerminalUi::OnShowSettings(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    if (self->settings_screen_ == nullptr) {
        return;
    }

    int brightness = Board::GetInstance().GetBacklight()->brightness();
    if (brightness <= 0) {
        brightness = 70;
    }
    lv_slider_set_value(self->brightness_slider_, brightness, LV_ANIM_OFF);

    int volume = Board::GetInstance().GetAudioCodec()->output_volume();
    lv_slider_set_value(self->volume_slider_, volume, LV_ANIM_OFF);

    time_t now_seconds = time(nullptr);
    struct tm local = {};
    localtime_r(&now_seconds, &local);
    if (local.tm_year + 1900 >= 2024) {
        self->manual_time_ = local;
    } else {
        // 尚未对时：从 2024-01-01 00:00 开始手动设置
        self->manual_time_ = {};
        self->manual_time_.tm_year = 2024 - 1900;
        self->manual_time_.tm_mon = 0;
        self->manual_time_.tm_mday = 1;
        self->manual_time_.tm_isdst = -1;
    }

    self->UpdateSettingsLabels();
    lv_screen_load(self->settings_screen_);
}

void TerminalUi::OnSettingsBack(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    if (self->desk_screen_ != nullptr) {
        lv_screen_load(self->desk_screen_);
    }
}

void TerminalUi::OnBrightnessChanged(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    lv_obj_t* slider = static_cast<lv_obj_t*>(lv_event_get_target(event));
    int value = lv_slider_get_value(slider);

    Backlight* backlight = Board::GetInstance().GetBacklight();
    if (backlight != nullptr) {
        if (lv_event_get_code(event) == LV_EVENT_RELEASED) {
            backlight->SetBrightness(value, true);  // 松手时持久化
        } else {
            backlight->SetBrightness(value);
        }
    }
    self->UpdateSettingsLabels();
}

void TerminalUi::OnVolumeChanged(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    lv_obj_t* slider = static_cast<lv_obj_t*>(lv_event_get_target(event));
    MusicPlayer::GetInstance().SetVolume(lv_slider_get_value(slider));
    self->UpdateSettingsLabels();
}

void TerminalUi::OnTimeHourMinus(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    self->manual_time_.tm_hour = (self->manual_time_.tm_hour + 23) % 24;
    self->UpdateSettingsLabels();
}

void TerminalUi::OnTimeHourPlus(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    self->manual_time_.tm_hour = (self->manual_time_.tm_hour + 1) % 24;
    self->UpdateSettingsLabels();
}

void TerminalUi::OnTimeMinuteMinus(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    self->manual_time_.tm_min = (self->manual_time_.tm_min + 59) % 60;
    self->UpdateSettingsLabels();
}

void TerminalUi::OnTimeMinutePlus(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    self->manual_time_.tm_min = (self->manual_time_.tm_min + 1) % 60;
    self->UpdateSettingsLabels();
}

void TerminalUi::OnApplyTime(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));

    self->manual_time_.tm_sec = 0;
    self->manual_time_.tm_isdst = -1;
    time_t t = mktime(&self->manual_time_);
    if (t <= 0) {
        return;
    }

    struct timeval tv = {.tv_sec = t, .tv_usec = 0};
    settimeofday(&tv, nullptr);

    // 同步写入 DS3231，掉电后仍保留
    if (self->time_cb_) {
        self->time_cb_(self->manual_time_);
    }

    struct tm local = {};
    localtime_r(&t, &local);
    self->manual_time_ = local;
    self->UpdateSettingsLabels();
    self->UpdateClockLabels(local);
}

void TerminalUi::OnShowGame(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    if (self->game_screen_ != nullptr) {
        lv_screen_load(self->game_screen_);
    }
}

void TerminalUi::OnGameMenuBack(lv_event_t* event)
{
    auto* self = static_cast<TerminalUi*>(lv_event_get_user_data(event));
    if (self->desk_screen_ != nullptr) {
        lv_screen_load(self->desk_screen_);
    }
}

void TerminalUi::OnStart2048(lv_event_t* event)
{
    static_cast<TerminalUi*>(lv_event_get_user_data(event))->StartGame(&Game2048::Start);
}

void TerminalUi::OnStartYang(lv_event_t* event)
{
    static_cast<TerminalUi*>(lv_event_get_user_data(event))->StartGame(&GameYang::Start);
}

void TerminalUi::OnStartMatch3(lv_event_t* event)
{
    static_cast<TerminalUi*>(lv_event_get_user_data(event))->StartGame(&GameMatch3::Start);
}

void TerminalUi::OnStartPvz(lv_event_t* event)
{
    static_cast<TerminalUi*>(lv_event_get_user_data(event))->StartGame(&GamePvz::Start);
}
