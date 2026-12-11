#include "ft6336u_touch.h"
#include "config.h"

#include <esp_lvgl_port.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#define TAG "Ft6336uTouch"

namespace {
constexpr uint8_t kRegStatus = 0x02;
}  // namespace

Ft6336uTouch::Ft6336uTouch(i2c_master_bus_handle_t bus, uint8_t addr, gpio_num_t rst_pin,
                           gpio_num_t int_pin)
    : int_pin_(int_pin) {
    if (rst_pin != GPIO_NUM_NC) {
        gpio_config_t io = {};
        io.pin_bit_mask = 1ULL << rst_pin;
        io.mode = GPIO_MODE_OUTPUT;
        ESP_ERROR_CHECK(gpio_config(&io));
        gpio_set_level(rst_pin, 0);
        vTaskDelay(pdMS_TO_TICKS(20));
        gpio_set_level(rst_pin, 1);
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    i2c_device_config_t dev_cfg = {};
    dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev_cfg.device_address = addr;
    dev_cfg.scl_speed_hz = 400 * 1000;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dev_cfg, &dev_));
    ESP_LOGI(TAG, "FT6336U ready at 0x%02x", addr);

    if (int_pin_ != GPIO_NUM_NC) {
        // FT6336U 的 INT 空闲为高、触摸时拉低；用双边沿覆盖按下与松开事件。
        // 使能内部上拉，避免 INT 悬空导致误触发。
        gpio_config_t int_io = {};
        int_io.pin_bit_mask = 1ULL << int_pin_;
        int_io.mode = GPIO_MODE_INPUT;
        int_io.pull_up_en = GPIO_PULLUP_ENABLE;
        int_io.pull_down_en = GPIO_PULLDOWN_DISABLE;
        int_io.intr_type = GPIO_INTR_ANYEDGE;
        ESP_ERROR_CHECK(gpio_config(&int_io));

        touch_sem_ = xSemaphoreCreateBinary();
        // gpio_install_isr_service 全局只能成功调用一次，已安装时返回
        // ESP_ERR_INVALID_STATE，属正常情况，忽略即可。
        esp_err_t err = gpio_install_isr_service(0);
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
            ESP_ERROR_CHECK(err);
        }
        ESP_ERROR_CHECK(gpio_isr_handler_add(int_pin_, IntIsrHandler, this));
        gpio_intr_enable(int_pin_);
        ESP_LOGI(TAG, "FT6336U INT enabled on GPIO %d", int_pin_);
    }
}

Ft6336uTouch::~Ft6336uTouch() {
    if (int_pin_ != GPIO_NUM_NC) {
        gpio_isr_handler_remove(int_pin_);
        gpio_intr_disable(int_pin_);
    }
    if (touch_sem_ != nullptr) {
        vSemaphoreDelete(touch_sem_);
        touch_sem_ = nullptr;
    }
}

void IRAM_ATTR Ft6336uTouch::IntIsrHandler(void* arg) {
    auto* self = static_cast<Ft6336uTouch*>(arg);
    if (self != nullptr && self->touch_sem_ != nullptr) {
        BaseType_t xHigherPriorityTaskWoken = pdFALSE;
        xSemaphoreGiveFromISR(self->touch_sem_, &xHigherPriorityTaskWoken);
        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    }
}

bool Ft6336uTouch::WaitForTouchSignal(TickType_t timeout) {
    if (touch_sem_ == nullptr) {
        return false;
    }
    return xSemaphoreTake(touch_sem_, timeout) == pdTRUE;
}

bool Ft6336uTouch::ReadPoint(uint16_t& x, uint16_t& y) {
    if (dev_ == nullptr) {
        return false;
    }

    uint8_t reg = kRegStatus;
    uint8_t buf[5] = {};
    if (i2c_master_transmit_receive(dev_, &reg, 1, buf, sizeof(buf), 20) != ESP_OK) {
        return false;
    }

    if ((buf[0] & 0x0F) == 0) {
        return false;
    }

    uint16_t raw_x = ((buf[1] & 0x0F) << 8) | buf[2];
    uint16_t raw_y = ((buf[3] & 0x0F) << 8) | buf[4];

    // 与屏幕旋转保持一致，方向不对时调整 config.h 里的三个宏
#if TOUCH_SWAP_XY
    x = raw_y;
    y = raw_x;
#else
    x = raw_x;
    y = raw_y;
#endif

#if TOUCH_MIRROR_X
    x = (DISPLAY_WIDTH - 1) - x;
#endif
#if TOUCH_MIRROR_Y
    y = (DISPLAY_HEIGHT - 1) - y;
#endif

    if (x >= DISPLAY_WIDTH) x = DISPLAY_WIDTH - 1;
    if (y >= DISPLAY_HEIGHT) y = DISPLAY_HEIGHT - 1;
    return true;
}

void Ft6336uTouch::ReadCallback(lv_indev_t* indev, lv_indev_data_t* data) {
    auto* self = static_cast<Ft6336uTouch*>(lv_indev_get_user_data(indev));
    if (self == nullptr) {
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }

    uint16_t x = 0;
    uint16_t y = 0;
    if (self->ReadPoint(x, y)) {
        self->last_x_ = x;
        self->last_y_ = y;
        data->state = LV_INDEV_STATE_PRESSED;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }
    data->point.x = self->last_x_;
    data->point.y = self->last_y_;
}

void Ft6336uTouch::RegisterLvgl() {
    if (!lvgl_port_lock(0)) {
        ESP_LOGE(TAG, "Failed to lock LVGL");
        return;
    }

    lv_indev_t* indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, ReadCallback);
    lv_indev_set_user_data(indev, this);

    lvgl_port_unlock();
    ESP_LOGI(TAG, "LVGL touch registered");
}
