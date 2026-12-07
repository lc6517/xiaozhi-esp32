#pragma once

#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <lvgl.h>

/**
 * FT6336U 电容触摸驱动（LVGL 指针输入设备）。
 *
 * 只使用轮询读取，INT 引脚保留但未使用。
 * 寄存器：0x02 触摸状态（低 4 位为触点数），0x03~0x06 为 X/Y 高低字节。
 */
class Ft6336uTouch {
public:
    Ft6336uTouch(i2c_master_bus_handle_t bus, uint8_t addr, gpio_num_t rst_pin);
    void RegisterLvgl();

    // 读取当前触点，供 LVGL 与触摸唤醒轮询共用
    bool ReadPoint(uint16_t& x, uint16_t& y);

private:
    static void ReadCallback(lv_indev_t* indev, lv_indev_data_t* data);

    i2c_master_dev_handle_t dev_ = nullptr;
    uint16_t last_x_ = 0;
    uint16_t last_y_ = 0;
};
