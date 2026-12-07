#ifndef LC_GAME_UTILS_H
#define LC_GAME_UTILS_H

#include <functional>
#include <lvgl.h>

// 游戏共用 UI 工具：深色主题、返回按钮、标题、通用按钮。
// 所有游戏共享一套配色与字体，字体由 TerminalUi 在初始化时注入。
namespace game_utils {

// 注入游戏使用的默认字体（含中文），由 TerminalUi::Init 调用一次。
void SetTextFont(const lv_font_t* font);
const lv_font_t* TextFont();

// 配色（与 terminal_ui 深色主题一致）
constexpr uint32_t kColorBg = 0x0B1016;
constexpr uint32_t kColorCard = 0x1B2733;
constexpr uint32_t kColorAccent = 0x5FC4C9;
constexpr uint32_t kColorText = 0xE8F1F8;
constexpr uint32_t kColorMuted = 0x8FA6B5;
constexpr uint32_t kColorOrange = 0xFF8700;
constexpr uint32_t kColorGreen = 0x4CAF50;
constexpr uint32_t kColorRed = 0xE53935;

// 顶部居中标题
lv_obj_t* CreateTitle(lv_obj_t* parent, const char* title);

// 左上角返回按钮（32x32），点击调用 on_exit
lv_obj_t* CreateBackButton(lv_obj_t* parent, std::function<void()> on_exit);

// 通用游戏按钮：深色卡片 + 居中文字，点击调用 on_click
lv_obj_t* MakeButton(lv_obj_t* parent, const char* text, int x, int y, int w, int h,
                     std::function<void()> on_click);

// 带自定义背景色的按钮
lv_obj_t* MakeButton(lv_obj_t* parent, const char* text, int x, int y, int w, int h,
                     uint32_t bg_color, std::function<void()> on_click);

// 游戏结束/胜利遮罩：居中显示标题+副标题+「重开」按钮。
// 返回遮罩对象，游戏在重开时负责 lv_obj_delete 释放。
lv_obj_t* ShowEndOverlay(lv_obj_t* parent, const char* title, const char* subtitle,
                         std::function<void()> on_restart);

}  // namespace game_utils

#endif  // LC_GAME_UTILS_H
