#pragma once

#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <esp_attr.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <lvgl.h>

/**
 * FT6336U 电容触摸驱动（LVGL 指针输入设备）。
 *
 * 坐标读取走 LVGL 轮询；INT 引脚（低有效）接 MCU 输入双边沿中断，
 * 用于低功耗唤醒：中断里只发信号量，任务侧再读坐标判断按下沿。
 * 寄存器：0x02 触摸状态（低 4 位为触点数），0x03~0x06 为 X/Y 高低字节。
 */
class Ft6336uTouch {
public:
    Ft6336uTouch(i2c_master_bus_handle_t bus, uint8_t addr, gpio_num_t rst_pin,
                 gpio_num_t int_pin);
    ~Ft6336uTouch();

    void RegisterLvgl();

    // 读取当前触点，供 LVGL 与触摸唤醒共用
    bool ReadPoint(uint16_t& x, uint16_t& y);

    // 阻塞等待一次 INT 中断信号（由 ISR 投递信号量），返回是否收到
    bool WaitForTouchSignal(TickType_t timeout = portMAX_DELAY);

private:
    static void ReadCallback(lv_indev_t* indev, lv_indev_data_t* data);
    static void IRAM_ATTR IntIsrHandler(void* arg);

    i2c_master_dev_handle_t dev_ = nullptr;
    uint16_t last_x_ = 0;
    uint16_t last_y_ = 0;

    gpio_num_t int_pin_ = GPIO_NUM_NC;
    SemaphoreHandle_t touch_sem_ = nullptr;
};
