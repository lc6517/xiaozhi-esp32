#include "ds3231.h"

#include <esp_log.h>
#include <sys/time.h>

#define TAG "Ds3231"

namespace {
constexpr uint8_t kRegTime = 0x00;

uint8_t BcdToDec(uint8_t v) {
    return static_cast<uint8_t>((v >> 4) * 10 + (v & 0x0F));
}

uint8_t DecToBcd(uint8_t v) {
    return static_cast<uint8_t>(((v / 10) << 4) | (v % 10));
}
}  // namespace

Ds3231::Ds3231(i2c_master_bus_handle_t bus, uint8_t addr) {
    i2c_device_config_t dev_cfg = {};
    dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev_cfg.device_address = addr;
    dev_cfg.scl_speed_hz = 400 * 1000;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dev_cfg, &dev_));
}

bool Ds3231::ReadTime(struct tm& out) {
    if (dev_ == nullptr) {
        return false;
    }

    uint8_t reg = kRegTime;
    uint8_t buf[7] = {};
    if (i2c_master_transmit_receive(dev_, &reg, 1, buf, sizeof(buf), 20) != ESP_OK) {
        return false;
    }

    uint8_t sec = BcdToDec(buf[0] & 0x7F);
    uint8_t min = BcdToDec(buf[1]);
    // 小时寄存器 bit6 为 12/24 小时制标志，这里统一按 24 小时制解析
    uint8_t hour = (buf[2] & 0x40) ? (BcdToDec(buf[2] & 0x1F) % 12 + ((buf[2] & 0x20) ? 12 : 0))
                                   : BcdToDec(buf[2] & 0x3F);
    uint8_t mday = BcdToDec(buf[4]);
    uint8_t mon = BcdToDec(buf[5] & 0x1F);
    uint8_t year = BcdToDec(buf[6]);

    if (sec > 59 || min > 59 || hour > 23 || mday < 1 || mday > 31 || mon < 1 || mon > 12) {
        return false;
    }

    out = {};
    out.tm_sec = sec;
    out.tm_min = min;
    out.tm_hour = hour;
    out.tm_mday = mday;
    out.tm_mon = mon - 1;
    out.tm_year = 2000 + year - 1900;
    out.tm_isdst = -1;
    return true;
}

bool Ds3231::SetTime(const struct tm& time) {
    if (dev_ == nullptr) {
        return false;
    }

    // DS3231 写时序要求：第一个字节是起始寄存器地址（0x00 = 秒寄存器），
    // 其后才是连续 7 字节的时间数据。若直接发送时间数据，首字节会被当作
    // 寄存器地址，导致时间被写到错误的寄存器（从 0x07 控制寄存器开始）。
    uint8_t buf[8] = {
        kRegTime,                                              // 起始寄存器地址 0x00
        DecToBcd(static_cast<uint8_t>(time.tm_sec % 60)),
        DecToBcd(static_cast<uint8_t>(time.tm_min % 60)),
        DecToBcd(static_cast<uint8_t>(time.tm_hour % 24)),  // 24 小时制
        static_cast<uint8_t>(time.tm_wday + 1),            // DS3231: 1=周日
        DecToBcd(static_cast<uint8_t>(time.tm_mday)),
        DecToBcd(static_cast<uint8_t>(time.tm_mon + 1)),
        DecToBcd(static_cast<uint8_t>((time.tm_year + 1900) % 100)),
    };

    if (i2c_master_transmit(dev_, buf, sizeof(buf), 20) != ESP_OK) {
        ESP_LOGW(TAG, "write time failed");
        return false;
    }

    // 清除 OSF（振荡器停振标志），标记 RTC 已正常运行
    uint8_t reg = 0x0F;
    uint8_t status = 0;
    if (i2c_master_transmit_receive(dev_, &reg, 1, &status, 1, 20) == ESP_OK) {
        uint8_t write[2] = {0x0F, static_cast<uint8_t>(status & ~0x80)};
        i2c_master_transmit(dev_, write, sizeof(write), 20);
    }

    ESP_LOGI(TAG, "DS3231 time set: %04d-%02d-%02d %02d:%02d:%02d",
             time.tm_year + 1900, time.tm_mon + 1, time.tm_mday,
             time.tm_hour, time.tm_min, time.tm_sec);
    return true;
}

bool Ds3231::ApplySystemTime() {
    struct tm rtc_time = {};
    if (!ReadTime(rtc_time)) {
        return false;
    }
    if (rtc_time.tm_year < 120) {  // 早于 2020 年视为未校准
        ESP_LOGW(TAG, "RTC time looks invalid, skip applying");
        return false;
    }

    time_t t = mktime(&rtc_time);
    if (t <= 0) {
        return false;
    }
    struct timeval tv = {.tv_sec = t, .tv_usec = 0};
    settimeofday(&tv, nullptr);
    ESP_LOGI(TAG, "System time set from DS3231: %04d-%02d-%02d %02d:%02d:%02d",
             rtc_time.tm_year + 1900, rtc_time.tm_mon + 1, rtc_time.tm_mday,
             rtc_time.tm_hour, rtc_time.tm_min, rtc_time.tm_sec);
    return true;
}
