# lc-terminal-3 板卡（路线 B）

把本项目（`esp32s3-lvgl-terminal-3.0`）的硬件接入 `78/xiaozhi-esp32` 官方固件。

## 用法

1. 克隆官方固件：

   ```bash
   git clone --depth 1 https://github.com/78/xiaozhi-esp32.git
   ```

2. 把本目录整体复制到官方仓库：

   ```bash
   cp -r idf/boards/lc-terminal-3 xiaozhi-esp32/main/boards/
   ```

3. 在官方仓库加两处注册（官方要求，不能只放目录）：

   `main/Kconfig.projbuild` 的 `choice BOARD_TYPE` 内：

   ```kconfig
   config BOARD_TYPE_LC_TERMINAL_3
       bool "LC Terminal 3 (ESP32-S3 320x240 LVGL)"
       depends on IDF_TARGET_ESP32S3
   ```

   `main/CMakeLists.txt` 的板卡链中：

   ```cmake
   elseif(CONFIG_BOARD_TYPE_LC_TERMINAL_3)
       set(BOARD_DIR "lc-terminal-3")
       set(BUILTIN_TEXT_FONT font_puhui_basic_20_4)
       set(BUILTIN_ICON_FONT font_awesome_20_4)
       set(DEFAULT_EMOJI_COLLECTION twemoji_64)
   ```

4. 编译（需 ESP-IDF 6.1+）：

   ```bash
   cd xiaozhi-esp32
   python scripts/build.py lc-terminal-3
   ```

5. 烧录：

   ```bash
   idf.py -p <PORT> flash monitor
   ```

## 引脚

| 功能 | 引脚 |
| --- | --- |
| TFT SCK / MOSI / MISO | 12 / 11 / 14（MISO 未使用） |
| TFT CS / DC / RST / BL | 9 / 10 / 5 / 13 |
| 麦克风 SCK / WS / SD | 38 / 45 / 39 |
| 功放 BCLK / LRCK / DIN | 41 / 40 / 42 |
| 触摸 SDA / SCL / RST / INT | 15 / 6 / 7 / 2 |
| DS3231 I2C / INT | 15 / 6 / 4 |
| SD 卡 SCK / MOSI / MISO / CS | 17 / 18 / 8 / 16 |
| BOOT | 0 |

## 关键配置

- 16MB Flash + 8MB **Octal** PSRAM：`config.json` 中已设置
  `CONFIG_ESPTOOLPY_FLASHSIZE_16MB` 与 `CONFIG_SPIRAM_MODE_OCT`。
- 屏幕方向：`swap_xy=true`、`mirror_y=true`，对应原工程 `tft.setRotation(3)`；
  若画面方向或颜色不对，优先调整这两项与 `esp_lcd_panel_invert_color`。
- 音频：`NoAudioCodecSimplex`，输入 16kHz、输出 24kHz。
- GPIO39~42 用于音频后不能再接外部 JTAG，调试走 USB Serial/JTAG。

## 待办

- [ ] FT6336U 触摸驱动（I2C 0x38）
- [ ] DS3231 读取与 1Hz 中断
- [ ] SD 卡挂载
- [ ] 原有 LVGL 界面迁移（LVGL 8 → 9）
