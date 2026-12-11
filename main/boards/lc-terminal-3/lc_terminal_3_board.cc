#include "wifi_board.h"
#include "display/lcd_display.h"
#include "codecs/no_audio_codec.h"
#include "application.h"
#include "button.h"
#include "config.h"
#include "ds3231.h"
#include "ft6336u_touch.h"
#include "mcp_server.h"
#include "music_player.h"
#include "power_save_timer.h"
#include "sd_card.h"
#include "terminal_ui.h"

#include <esp_log.h>
#include <esp_lcd_panel_vendor.h>
#include <driver/i2c_master.h>
#include <driver/spi_master.h>

#include <ctime>
#include <cstdlib>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#define TAG "LcTerminal3"

class LcTerminal3Board : public WifiBoard {
private:
    Button boot_button_;
    LcDisplay* display_ = nullptr;
    PowerSaveTimer* power_save_timer_ = nullptr;
    i2c_master_bus_handle_t i2c_bus_ = nullptr;
    Ft6336uTouch* touch_ = nullptr;
    Ds3231* rtc_ = nullptr;

    void InitializePowerSaveTimer() {
        power_save_timer_ = new PowerSaveTimer(-1, 300, -1);
        power_save_timer_->OnEnterSleepMode([this]() {
            GetDisplay()->SetPowerSaveMode(true);
            GetBacklight()->SetBrightness(10);
        });
        power_save_timer_->OnExitSleepMode([this]() {
            GetDisplay()->SetPowerSaveMode(false);
            GetBacklight()->RestoreBrightness();
        });
        power_save_timer_->SetEnabled(true);
    }

    void InitializeSpi() {
        spi_bus_config_t buscfg = {};
        buscfg.mosi_io_num = DISPLAY_MOSI_PIN;
        buscfg.miso_io_num = GPIO_NUM_NC;
        buscfg.sclk_io_num = DISPLAY_CLK_PIN;
        buscfg.quadwp_io_num = GPIO_NUM_NC;
        buscfg.quadhd_io_num = GPIO_NUM_NC;
        buscfg.max_transfer_sz = DISPLAY_WIDTH * DISPLAY_HEIGHT * sizeof(uint16_t);
        ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO));
    }

    void InitializeDisplay() {
        esp_lcd_panel_io_handle_t panel_io = nullptr;
        esp_lcd_panel_handle_t panel = nullptr;

        ESP_LOGD(TAG, "Install panel IO");
        esp_lcd_panel_io_spi_config_t io_config = {};
        io_config.cs_gpio_num = DISPLAY_CS_PIN;
        io_config.dc_gpio_num = DISPLAY_DC_PIN;
        io_config.spi_mode = DISPLAY_SPI_MODE;
        io_config.pclk_hz = 40 * 1000 * 1000;
        io_config.trans_queue_depth = 10;
        io_config.lcd_cmd_bits = 8;
        io_config.lcd_param_bits = 8;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI2_HOST, &io_config, &panel_io));

        ESP_LOGD(TAG, "Install ST7789 driver");
        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = DISPLAY_RST_PIN;
        panel_config.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
        panel_config.bits_per_pixel = 16;
        ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(panel_io, &panel_config, &panel));

        ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
        ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
        ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel, true));
        ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(panel, DISPLAY_SWAP_XY));
        ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y));
        ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));

        display_ = new LcDisplay(panel_io, panel, DISPLAY_WIDTH, DISPLAY_HEIGHT,
                                 DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y,
                                 DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY);
        display_->ui().SetWakeCallback([this]() {
            if (power_save_timer_ != nullptr) {
                power_save_timer_->WakeUp();
            }
        });
        // 设置页手动时间：写入 DS3231 持久保存
        display_->ui().SetTimeCallback([this](const struct tm& t) {
            return rtc_ != nullptr && rtc_->SetTime(t);
        });
    }

    void InitializeI2c() {
        i2c_master_bus_config_t bus_cfg = {};
        bus_cfg.i2c_port = I2C_NUM_0;
        bus_cfg.sda_io_num = TOUCH_I2C_SDA_PIN;
        bus_cfg.scl_io_num = TOUCH_I2C_SCL_PIN;
        bus_cfg.clk_source = I2C_CLK_SRC_DEFAULT;
        bus_cfg.glitch_ignore_cnt = 7;
        bus_cfg.flags.enable_internal_pullup = 1;
        ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &i2c_bus_));
    }

    void InitializeTouch() {
        touch_ = new Ft6336uTouch(i2c_bus_, 0x38, TOUCH_RST_PIN, TOUCH_INT_PIN);
        touch_->RegisterLvgl();
    }

    void InitializeRtc() {
        rtc_ = new Ds3231(i2c_bus_, 0x68);
        if (!rtc_->ApplySystemTime()) {
            ESP_LOGW(TAG, "DS3231 not available or not calibrated");
        }
    }

    void InitializeButtons() {
        boot_button_.OnClick([this]() {
            power_save_timer_->WakeUp();
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterWifiConfigMode();
                return;
            }
            app.ToggleChatState();
        });

        boot_button_.OnLongPress([this]() {
            power_save_timer_->WakeUp();
            EnterWifiConfigMode();
        });
    }

    void InitializeTouchWake() {
        if (touch_ == nullptr || power_save_timer_ == nullptr) {
            return;
        }
        // INT 中断驱动：任务阻塞在信号量上，空闲时不再每 100ms 轮询 I2C。
        // 1 秒超时兜底一次轮询，防止触摸芯片中断丢失（如休眠期间漏触发）。
        xTaskCreate([](void* arg) {
            auto* self = static_cast<LcTerminal3Board*>(arg);
            bool was_pressed = false;
            while (true) {
                self->touch_->WaitForTouchSignal(pdMS_TO_TICKS(1000));
                uint16_t x = 0;
                uint16_t y = 0;
                bool pressed = self->touch_->ReadPoint(x, y);
                // 只在按下沿唤醒，避免长按期间反复重置空闲计时
                if (pressed && !was_pressed) {
                    self->power_save_timer_->WakeUp();
                }
                was_pressed = pressed;
            }
        }, "touch_wake", 3072, this, 2, nullptr);
    }

    void InitializeTools() {
        auto& mcp_server = McpServer::GetInstance();

        mcp_server.AddTool(
            "self.alarm.set",
            "Set an alarm clock on the device. There are up to 8 alarms (index 1-8). "
            "Use this when the user asks to set, change, enable or disable an alarm, "
            "e.g. 'wake me at 7:30' or 'turn off the 7 o'clock alarm'.\n"
            "Args:\n"
            "  `index`: alarm slot 1-8. Pick a free slot or the one the user specified.\n"
            "  `hour`: 0-23 (24-hour clock).\n"
            "  `minute`: 0-59.\n"
            "  `enabled`: true to turn the alarm on, false to turn it off.\n"
            "Call `self.alarm.list` first if you need to know which slots are free.",
            PropertyList({Property("index", kPropertyTypeInteger, 1, 8),
                          Property("hour", kPropertyTypeInteger, 0, 23),
                          Property("minute", kPropertyTypeInteger, 0, 59),
                          Property("enabled", kPropertyTypeBoolean)}),
            [this](const PropertyList& properties) -> ReturnValue {
                int index = properties["index"].value<int>();
                int hour = properties["hour"].value<int>();
                int minute = properties["minute"].value<int>();
                bool enabled = properties["enabled"].value<bool>();
                if (display_ == nullptr) {
                    return false;
                }
                return display_->ui().SetAlarmFromTool(index - 1, hour, minute, enabled);
            });

        mcp_server.AddTool(
            "self.alarm.list",
            "List all alarm clocks configured on the device. Returns a JSON array of "
            "8 alarms, each with `index` (1-8), `hour` (0-23), `minute` (0-59) and "
            "`enabled`. Use this before setting an alarm to find a free slot, or when "
            "the user asks what alarms are set.",
            PropertyList(),
            [this](const PropertyList& properties) -> ReturnValue {
                if (display_ == nullptr) {
                    return false;
                }
                cJSON* alarms = display_->ui().GetAlarmsJson();
                if (alarms == nullptr) {
                    return false;
                }
                return alarms;
            });
    }

public:
    LcTerminal3Board() : boot_button_(BOOT_BUTTON_GPIO) {
        setenv("TZ", LC_TIMEZONE, 1);
        tzset();
        InitializePowerSaveTimer();
        InitializeSpi();
        InitializeDisplay();
        InitializeI2c();
        InitializeTouch();
        InitializeRtc();
        InitializeButtons();
        InitializeTools();
        InitializeTouchWake();
        SdCard::Mount();
        MusicPlayer::GetInstance().Init();
        GetBacklight()->RestoreBrightness();
    }

    virtual AudioCodec* GetAudioCodec() override {
        static NoAudioCodecSimplex audio_codec(
            AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_SPK_GPIO_BCLK, AUDIO_I2S_SPK_GPIO_LRCK, AUDIO_I2S_SPK_GPIO_DOUT,
            AUDIO_I2S_MIC_GPIO_SCK, AUDIO_I2S_MIC_GPIO_WS, AUDIO_I2S_MIC_GPIO_DIN);
        return &audio_codec;
    }

    virtual Display* GetDisplay() override {
        return display_;
    }

    virtual Backlight* GetBacklight() override {
        static PwmBacklight backlight(DISPLAY_BACKLIGHT_PIN, DISPLAY_BACKLIGHT_OUTPUT_INVERT);
        return &backlight;
    }

    virtual void SetPowerSaveLevel(PowerSaveLevel level) override {
        if (level != PowerSaveLevel::LOW_POWER) {
            power_save_timer_->WakeUp();
        }
        WifiBoard::SetPowerSaveLevel(level);
    }
};

DECLARE_BOARD(LcTerminal3Board);
