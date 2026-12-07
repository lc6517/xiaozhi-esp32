#pragma once

#include <driver/i2c_master.h>

#include <ctime>

/**
 * DS3231 RTC 最小驱动：读取当前时间并可选写入系统时钟。
 * 与 FT6336U 共用 I2C 总线（地址 0x68）。
 */
class Ds3231 {
public:
    explicit Ds3231(i2c_master_bus_handle_t bus, uint8_t addr = 0x68);

    bool ReadTime(struct tm& out);
    /** 把本地时间写入 RTC（同时清除 OSF 标志），返回是否成功。 */
    bool SetTime(const struct tm& time);
    /** 读取 RTC 并写入 ESP32 系统时间，返回是否成功。 */
    bool ApplySystemTime();

private:
    i2c_master_dev_handle_t dev_ = nullptr;
};
