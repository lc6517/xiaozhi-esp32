#ifndef LC_FLIP_CLOCK_H
#define LC_FLIP_CLOCK_H

#include <lvgl.h>

// 在 parent 顶部居中创建 HH:MM:SS 翻页时钟（含倒影），整体高度约 86px。
// 内部自带 20fps 定时器，仅在时钟所属界面可见时刷新。
void LcFlipClockInit(lv_obj_t* parent);

#endif  // LC_FLIP_CLOCK_H
