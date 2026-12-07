#include "flip_clock.h"

#include <esp_heap_caps.h>
#include <esp_log.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>

#include "config.h"
#include "src/draw/lv_draw.h"
#include "src/draw/lv_draw_label.h"
#include "src/draw/lv_draw_rect.h"

#define TAG "FlipClock"

/*
 * 移植自路线 A 的翻页时钟：数字按上下两半渲染，翻页时把半张卡片切成条带
 * 做梯形形变模拟透视，再用侧边厚度色块补出机械翻页片的观感。
 * 画布使用 LVGL 9 的 ARGB8888 格式（4 字节/像素），缓冲放在 PSRAM。
 */

namespace {

constexpr int CW = 40;                 // 单张卡片宽
constexpr int CH = 60;                 // 单张卡片高
constexpr int HALF = CH / 2;           // 上下两半分界
constexpr int GAP = 3;                 // 同组两张卡片间距
constexpr int COLON_W = 8;
constexpr int N_STRIPS = 10;           // 每个半页切成的条带数
constexpr int STRIP_ROWS = HALF / N_STRIPS;
constexpr int STRIP_W = 6 * CW + 7 * GAP + 2 * COLON_W;
constexpr int STRIP_X = (DISPLAY_WIDTH - STRIP_W) / 2;
constexpr int STRIP_Y = 0;

constexpr int REFL_H = 16;
constexpr int REFL_Y = STRIP_Y + CH + 2;
constexpr int REFL_ALPHA_MAX = 180;

constexpr int FPS = 20;
constexpr int TOTAL_FRAMES = 20;
constexpr int ANIM_HALF = 10;

constexpr uint32_t CARD_BG = 0x1B2733;
constexpr uint32_t DIGIT_CLR = 0xE8F1F8;
constexpr uint32_t COLON_CLR = 0x5FC4C9;
constexpr uint32_t THICK_CLR = 0x2A3B4A;
constexpr lv_opa_t CARD_OPA = 255;
constexpr float kPi = 3.14159265358979323846f;

constexpr size_t kFrameBytes = static_cast<size_t>(STRIP_W) * CH * 4;
constexpr size_t kTmpBytes = static_cast<size_t>(CW) * CH * 4;
constexpr size_t kReflBytes = static_cast<size_t>(STRIP_W) * REFL_H * 4;

struct StripEntry {
    int8_t dy_top;
    int8_t dy_bot;
    int8_t ext;
};

struct FlipEntry {
    StripEntry upper[N_STRIPS];
    StripEntry lower[N_STRIPS];
};

struct Digit {
    uint8_t cur;
    uint8_t old;
    int8_t frame;  // -1 表示没有动画
    bool animating;
};

FlipEntry s_flip[ANIM_HALF];
Digit s_digits[6];

int16_t s_digit_x[6];
int16_t s_colon_x[2];

lv_obj_t* s_frame_canvas = nullptr;
lv_obj_t* s_tmp_canvas = nullptr;
lv_obj_t* s_refl_canvas = nullptr;
lv_timer_t* s_timer = nullptr;

uint8_t* s_frame_buf = nullptr;
uint8_t* s_tmp_buf = nullptr;
uint8_t* s_refl_buf = nullptr;

uint8_t* AllocCanvasBuf(size_t bytes)
{
    uint8_t* p = static_cast<uint8_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (p == nullptr) {
        p = static_cast<uint8_t*>(heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    }
    if (p != nullptr) {
        std::memset(p, 0, bytes);
    }
    return p;
}

inline uint8_t* FramePx(int x, int y)
{
    return s_frame_buf + (static_cast<size_t>(y) * STRIP_W + x) * 4;
}

inline uint8_t* TmpPx(int x, int y)
{
    return s_tmp_buf + (static_cast<size_t>(y) * CW + x) * 4;
}

inline void PutPx(uint8_t* px, uint32_t rgb, uint8_t alpha)
{
    lv_color32_t color = lv_color_to_32(lv_color_hex(rgb), alpha);
    std::memcpy(px, &color, sizeof(color));
}

void CalcFlipTable()
{
    for (int f = 0; f < ANIM_HALF; ++f) {
        const float angle = static_cast<float>(f) / ANIM_HALF * kPi / 2.0f;
        const int vis = std::max(1, static_cast<int>(std::roundf(HALF * std::cos(angle))));
        const float widen = 0.25f * std::sin(angle);
        for (int i = 0; i < N_STRIPS; ++i) {
            const float t = static_cast<float>(i) / N_STRIPS;
            const float sh = static_cast<float>(vis) / N_STRIPS;
            s_flip[f].upper[i] = {
                static_cast<int8_t>(std::roundf(-vis + i * sh)),
                static_cast<int8_t>(std::roundf(-vis + (i + 1) * sh)),
                static_cast<int8_t>(std::roundf(widen * CW * (1 - t) / 2)),
            };
            s_flip[f].lower[i] = {
                static_cast<int8_t>(std::roundf(i * sh)),
                static_cast<int8_t>(std::roundf((i + 1) * sh)),
                static_cast<int8_t>(std::roundf(widen * CW * t / 2)),
            };
        }
    }
}

void CalcLayout()
{
    int x = 0;
    for (int g = 0; g < 3; ++g) {
        s_digit_x[g * 2] = x;
        s_digit_x[g * 2 + 1] = x + CW + GAP;
        x += 2 * CW + GAP;
        if (g < 2) {
            s_colon_x[g] = x + GAP + COLON_W / 2;
            x += GAP + COLON_W + GAP;
        }
    }
}

// 把某一位数字连同深色卡片渲染到临时画布
void RenderDigitTmp(uint8_t value)
{
    std::memset(s_tmp_buf, 0, kTmpBytes);

    lv_layer_t layer;
    lv_canvas_init_layer(s_tmp_canvas, &layer);

    lv_draw_fill_dsc_t fill;
    lv_draw_fill_dsc_init(&fill);
    fill.color = lv_color_hex(CARD_BG);
    fill.opa = CARD_OPA;
    fill.radius = 8;
    lv_area_t card_area = {0, 0, CW - 1, CH - 1};
    lv_draw_fill(&layer, &fill, &card_area);

    char text[2] = {static_cast<char>('0' + value), '\0'};
    lv_draw_label_dsc_t label;
    lv_draw_label_dsc_init(&label);
    label.color = lv_color_hex(DIGIT_CLR);
    label.font = &lv_font_montserrat_48;
    label.align = LV_TEXT_ALIGN_CENTER;
    label.text = text;

    const int line_h = label.font->line_height;
    const int ty = (CH - line_h) / 2;
    lv_area_t text_area = {0, ty, CW - 1, ty + line_h};
    lv_draw_label(&layer, &label, &text_area);

    lv_canvas_finish_layer(s_tmp_canvas, &layer);
}

void BlitRows(int dst_x, int y0, int y1)
{
    for (int y = y0; y < y1; ++y) {
        std::memcpy(FramePx(dst_x, y), TmpPx(0, y), CW * 4);
    }
}

void BlitFull(int dst_x)
{
    BlitRows(dst_x, 0, CH);
}

// 侧边厚度：在卡片左右各补 ext 像素的浅色块
void DrawThickness(int dst_x, int cy, int ext)
{
    for (int e = 0; e < ext; ++e) {
        const int lx = dst_x - 1 - e;
        const int rx = dst_x + CW + e;
        if (lx >= 0 && lx < STRIP_W) {
            PutPx(FramePx(lx, cy), THICK_CLR, CARD_OPA);
        }
        if (rx >= 0 && rx < STRIP_W) {
            PutPx(FramePx(rx, cy), THICK_CLR, CARD_OPA);
        }
    }
}

// 上半页向下折叠：源图取临时画布的上半部分
void DrawTrapezoidUpper(const StripEntry* strips, int dst_x)
{
    for (int i = 0; i < N_STRIPS; ++i) {
        const int dy_top = HALF + strips[i].dy_top;
        const int dy_bot = HALF + strips[i].dy_bot;
        const int dst_h = dy_bot - dy_top;
        if (dst_h < 1) {
            continue;
        }

        const int mid = dst_h >> 1;
        for (int y = 0; y < dst_h; ++y) {
            const int cy = dy_top + y;
            if (cy < 0 || cy >= CH) {
                continue;
            }
            const int src_y = i * STRIP_ROWS + (y < mid ? 0 : STRIP_ROWS - 1);
            std::memcpy(FramePx(dst_x, cy), TmpPx(0, src_y), CW * 4);
            DrawThickness(dst_x, cy, strips[i].ext);
        }
    }
}

// 下半页展开：源图取临时画布的下半部分
void DrawTrapezoidLower(const StripEntry* strips, int dst_x)
{
    for (int i = 0; i < N_STRIPS; ++i) {
        const int dy_top = strips[i].dy_top;
        const int dy_bot = strips[i].dy_bot;
        const int dst_h = dy_bot - dy_top;
        if (dst_h < 1) {
            continue;
        }

        const int mid = dst_h >> 1;
        for (int y = 0; y < dst_h; ++y) {
            const int cy = HALF + dy_top + y;
            if (cy < 0 || cy >= CH) {
                continue;
            }
            const int src_y = HALF + i * STRIP_ROWS + (y < mid ? 0 : STRIP_ROWS - 1);
            std::memcpy(FramePx(dst_x, cy), TmpPx(0, src_y), CW * 4);
            DrawThickness(dst_x, cy, strips[i].ext);
        }
    }
}

void ClearCard(int dst_x)
{
    for (int y = 0; y < CH; ++y) {
        std::memset(FramePx(dst_x, y), 0, CW * 4);
    }
}

void RenderCard(int index)
{
    Digit& digit = s_digits[index];
    const int dst_x = s_digit_x[index];

    ClearCard(dst_x);

    if (!digit.animating) {
        RenderDigitTmp(digit.cur);
        BlitFull(dst_x);
        return;
    }

    // 底层：新数字上半 + 旧数字下半
    RenderDigitTmp(digit.cur);
    BlitRows(dst_x, 0, HALF);
    RenderDigitTmp(digit.old);
    BlitRows(dst_x, HALF, CH);

    if (digit.frame < ANIM_HALF) {
        RenderDigitTmp(digit.old);
        DrawTrapezoidUpper(s_flip[digit.frame].upper, dst_x);
    } else {
        RenderDigitTmp(digit.cur);
        DrawTrapezoidLower(s_flip[TOTAL_FRAMES - 1 - digit.frame].lower, dst_x);
    }
}

void DrawColons()
{
    const int ys[2] = {CH * 3 / 10, CH * 7 / 10};

    for (int c = 0; c < 2; ++c) {
        const int cx = s_colon_x[c];
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                if (dx * dx + dy * dy > 5) {
                    continue;
                }
                for (int k = 0; k < 2; ++k) {
                    const int x = cx + dx;
                    const int y = ys[k] + dy;
                    if (x >= 0 && x < STRIP_W && y >= 0 && y < CH) {
                        PutPx(FramePx(x, y), COLON_CLR, 255);
                    }
                }
            }
        }
    }
}

// 用帧缓冲本身生成倒影：垂直翻转 + 逐行衰减
void BuildReflection()
{
    std::memset(s_refl_buf, 0, kReflBytes);

    for (int y = 0; y < REFL_H; ++y) {
        const int src_y = CH - 1 - y;
        if (src_y < 0) {
            break;
        }

        const uint32_t remain = REFL_H - 1 - y;
        const uint32_t fade = static_cast<uint32_t>(REFL_ALPHA_MAX) * remain * remain /
                              ((REFL_H - 1) * (REFL_H - 1));

        const uint8_t* src = FramePx(0, src_y);
        uint8_t* dst = s_refl_buf + static_cast<size_t>(y) * STRIP_W * 4;
        for (int x = 0; x < STRIP_W; ++x) {
            dst[x * 4 + 0] = src[x * 4 + 0];
            dst[x * 4 + 1] = src[x * 4 + 1];
            dst[x * 4 + 2] = src[x * 4 + 2];
            dst[x * 4 + 3] = static_cast<uint8_t>(static_cast<uint32_t>(src[x * 4 + 3]) * fade / 255);
        }
    }

    lv_obj_invalidate(s_refl_canvas);
}

void RenderFrame()
{
    for (int i = 0; i < 6; ++i) {
        RenderCard(i);
    }
    DrawColons();
    lv_obj_invalidate(s_frame_canvas);
    BuildReflection();
}

void OnCanvasDeleted(lv_event_t*)
{
    if (s_timer != nullptr) {
        lv_timer_delete(s_timer);
        s_timer = nullptr;
    }
    if (s_frame_buf != nullptr) {
        heap_caps_free(s_frame_buf);
        s_frame_buf = nullptr;
    }
    if (s_tmp_buf != nullptr) {
        heap_caps_free(s_tmp_buf);
        s_tmp_buf = nullptr;
    }
    if (s_refl_buf != nullptr) {
        heap_caps_free(s_refl_buf);
        s_refl_buf = nullptr;
    }
    s_frame_canvas = nullptr;
    s_tmp_canvas = nullptr;
    s_refl_canvas = nullptr;
}

void ReadClockValues(int values[6])
{
    time_t now_seconds = time(nullptr);
    struct tm now = {};
    localtime_r(&now_seconds, &now);
    if (now.tm_year + 1900 < 2024) {
        for (int i = 0; i < 6; ++i) {
            values[i] = 0;
        }
        return;
    }
    values[0] = now.tm_hour / 10;
    values[1] = now.tm_hour % 10;
    values[2] = now.tm_min / 10;
    values[3] = now.tm_min % 10;
    values[4] = now.tm_sec / 10;
    values[5] = now.tm_sec % 10;
}

void ClockTick(lv_timer_t*)
{
    if (s_frame_canvas == nullptr || s_refl_canvas == nullptr) {
        return;
    }
    // 时钟所在界面不可见时跳过渲染，节省 CPU
    if (lv_obj_get_screen(s_frame_canvas) != lv_screen_active()) {
        return;
    }

    int values[6] = {};
    ReadClockValues(values);

    bool started = false;
    bool has_animation = false;
    for (int i = 0; i < 6; ++i) {
        if (s_digits[i].cur != values[i]) {
            s_digits[i].old = s_digits[i].cur;
            s_digits[i].cur = static_cast<uint8_t>(values[i]);
            s_digits[i].frame = 0;
            s_digits[i].animating = true;
            started = true;
        }
        if (s_digits[i].animating) {
            has_animation = true;
        }
    }

    if (started || has_animation) {
        RenderFrame();
    }

    for (int i = 0; i < 6; ++i) {
        Digit& digit = s_digits[i];
        if (!digit.animating) {
            continue;
        }
        digit.frame++;
        if (digit.frame >= TOTAL_FRAMES) {
            digit.animating = false;
            digit.frame = -1;
        }
    }
}

}  // namespace

void LcFlipClockInit(lv_obj_t* parent)
{
    if (parent == nullptr || s_frame_canvas != nullptr) {
        return;
    }

    CalcLayout();
    CalcFlipTable();

    s_frame_buf = AllocCanvasBuf(kFrameBytes);
    s_tmp_buf = AllocCanvasBuf(kTmpBytes);
    s_refl_buf = AllocCanvasBuf(kReflBytes);
    if (s_frame_buf == nullptr || s_tmp_buf == nullptr || s_refl_buf == nullptr) {
        ESP_LOGE(TAG, "翻页时钟画布缓冲分配失败");
        if (s_frame_buf != nullptr) {
            heap_caps_free(s_frame_buf);
            s_frame_buf = nullptr;
        }
        if (s_tmp_buf != nullptr) {
            heap_caps_free(s_tmp_buf);
            s_tmp_buf = nullptr;
        }
        if (s_refl_buf != nullptr) {
            heap_caps_free(s_refl_buf);
            s_refl_buf = nullptr;
        }
        return;
    }

    s_frame_canvas = lv_canvas_create(parent);
    lv_canvas_set_buffer(s_frame_canvas, s_frame_buf, STRIP_W, CH, LV_COLOR_FORMAT_ARGB8888);
    lv_obj_remove_flag(s_frame_canvas, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(s_frame_canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(s_frame_canvas, STRIP_X, STRIP_Y);
    lv_obj_add_event_cb(s_frame_canvas, OnCanvasDeleted, LV_EVENT_DELETE, nullptr);

    s_tmp_canvas = lv_canvas_create(parent);
    lv_canvas_set_buffer(s_tmp_canvas, s_tmp_buf, CW, CH, LV_COLOR_FORMAT_ARGB8888);
    lv_obj_add_flag(s_tmp_canvas, LV_OBJ_FLAG_HIDDEN);

    s_refl_canvas = lv_canvas_create(parent);
    lv_canvas_set_buffer(s_refl_canvas, s_refl_buf, STRIP_W, REFL_H, LV_COLOR_FORMAT_ARGB8888);
    lv_obj_remove_flag(s_refl_canvas, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(s_refl_canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(s_refl_canvas, STRIP_X, REFL_Y);

    int values[6] = {};
    ReadClockValues(values);
    for (int i = 0; i < 6; ++i) {
        s_digits[i] = {static_cast<uint8_t>(values[i]), static_cast<uint8_t>(values[i]), -1, false};
    }

    RenderFrame();
    if (s_timer == nullptr) {
        s_timer = lv_timer_create(ClockTick, 1000 / FPS, nullptr);
    }
}
