#ifndef _BOARD_CONFIG_H_
#define _BOARD_CONFIG_H_

#include <driver/gpio.h>

/* ---------------- 音频 ---------------- */
#define AUDIO_INPUT_SAMPLE_RATE  16000
#define AUDIO_OUTPUT_SAMPLE_RATE 24000
#define AUDIO_I2S_METHOD_SIMPLEX   /* INMP441 + MAX98357A 两路独立 I2S */

/* INMP441 麦克风（I2S 输入） */
#define AUDIO_I2S_MIC_GPIO_WS   GPIO_NUM_45
#define AUDIO_I2S_MIC_GPIO_SCK  GPIO_NUM_38
#define AUDIO_I2S_MIC_GPIO_DIN  GPIO_NUM_39

/* MAX98357A 功放（I2S 输出） */
#define AUDIO_I2S_SPK_GPIO_BCLK GPIO_NUM_41
#define AUDIO_I2S_SPK_GPIO_LRCK GPIO_NUM_40
#define AUDIO_I2S_SPK_GPIO_DOUT GPIO_NUM_42

/* ---------------- 按键 ---------------- */
#define BOOT_BUTTON_GPIO        GPIO_NUM_0

/* ---------------- ST7789 320x240 SPI ---------------- */
#define DISPLAY_SPI_MODE        0
#define DISPLAY_CS_PIN          GPIO_NUM_9
#define DISPLAY_MOSI_PIN        GPIO_NUM_11
#define DISPLAY_MISO_PIN        GPIO_NUM_NC
#define DISPLAY_CLK_PIN         GPIO_NUM_12
#define DISPLAY_DC_PIN          GPIO_NUM_10
#define DISPLAY_RST_PIN         GPIO_NUM_5

#define DISPLAY_WIDTH           320
#define DISPLAY_HEIGHT          240
#define DISPLAY_MIRROR_X        false
#define DISPLAY_MIRROR_Y        true
#define DISPLAY_SWAP_XY         true
#define DISPLAY_OFFSET_X        0
#define DISPLAY_OFFSET_Y        0

#define DISPLAY_BACKLIGHT_PIN   GPIO_NUM_13
#define DISPLAY_BACKLIGHT_OUTPUT_INVERT false

/* ---------------- I2C：FT6336U(0x38) + DS3231(0x68) ---------------- */
#define TOUCH_I2C_SDA_PIN       GPIO_NUM_15
#define TOUCH_I2C_SCL_PIN       GPIO_NUM_6
#define TOUCH_RST_PIN           GPIO_NUM_7
#define TOUCH_INT_PIN           GPIO_NUM_2

/* 触摸坐标变换：与屏幕旋转对应，实机方向不对时调整这三项 */
#define TOUCH_SWAP_XY           1
#define TOUCH_MIRROR_X          0
#define TOUCH_MIRROR_Y          1

/* ---------------- SD 卡（SPI3，独立于屏幕 SPI2） ---------------- */
#define SD_CS_PIN               GPIO_NUM_16
#define SD_SCK_PIN              GPIO_NUM_17
#define SD_MISO_PIN             GPIO_NUM_18
#define SD_MOSI_PIN             GPIO_NUM_8
#define SD_MOUNT_POINT          "/sdcard"
#define SD_MUSIC_DIR            "/sdcard/music"
#define SD_RINGTONE_DIR         "/sdcard/ringtones"

/* ---------------- 桌面：天气与时区 ---------------- */
#define LC_TIMEZONE             "CST-8"
#define WEATHER_API_KEY         ""      /* 心知天气 API Key，留空则显示未配置 */
#define WEATHER_CITY            "Hefei" /* 心知天气城市，可用拼音或中文 */

#endif  // _BOARD_CONFIG_H_
