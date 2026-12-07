#include "game_utils.h"

#include <lvgl.h>

#include "config.h"

namespace game_utils {

namespace {
const lv_font_t* g_text_font = nullptr;

struct CbHolder {
    std::function<void()> fn;
};

void ClickTrampoline(lv_event_t* event) {
    auto* holder = static_cast<CbHolder*>(lv_event_get_user_data(event));
    if (holder != nullptr && holder->fn) {
        holder->fn();
    }
}

void DeleteTrampoline(lv_event_t* event) {
    auto* holder = static_cast<CbHolder*>(lv_event_get_user_data(event));
    delete holder;
}

lv_obj_t* MakeButtonImpl(lv_obj_t* parent, const char* text, int x, int y, int w, int h,
                         uint32_t bg_color, std::function<void()> on_click) {
    lv_obj_t* button = lv_button_create(parent);
    lv_obj_set_pos(button, x, y);
    lv_obj_set_size(button, w, h);
    lv_obj_set_style_bg_color(button, lv_color_hex(bg_color), 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(button, 6, 0);
    lv_obj_set_style_border_width(button, 0, 0);
    lv_obj_set_style_shadow_width(button, 0, 0);

    lv_obj_t* label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    lv_obj_set_style_text_color(label, lv_color_hex(kColorText), 0);
    lv_obj_set_style_text_font(label, TextFont(), 0);

    auto* holder = new CbHolder{std::move(on_click)};
    lv_obj_add_event_cb(button, ClickTrampoline, LV_EVENT_CLICKED, holder);
    lv_obj_add_event_cb(button, DeleteTrampoline, LV_EVENT_DELETE, holder);
    return button;
}
}  // namespace

void SetTextFont(const lv_font_t* font) {
    g_text_font = font;
}

const lv_font_t* TextFont() {
    return g_text_font != nullptr ? g_text_font : LV_FONT_DEFAULT;
}

lv_obj_t* CreateTitle(lv_obj_t* parent, const char* title) {
    lv_obj_t* label = lv_label_create(parent);
    lv_label_set_text(label, title);
    lv_obj_set_style_text_font(label, TextFont(), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(kColorMuted), 0);
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 8);
    return label;
}

lv_obj_t* CreateBackButton(lv_obj_t* parent, std::function<void()> on_exit) {
    return MakeButtonImpl(parent, "<", 4, 4, 36, 30, kColorCard, std::move(on_exit));
}

lv_obj_t* MakeButton(lv_obj_t* parent, const char* text, int x, int y, int w, int h,
                     std::function<void()> on_click) {
    return MakeButtonImpl(parent, text, x, y, w, h, kColorCard, std::move(on_click));
}

lv_obj_t* MakeButton(lv_obj_t* parent, const char* text, int x, int y, int w, int h,
                     uint32_t bg_color, std::function<void()> on_click) {
    return MakeButtonImpl(parent, text, x, y, w, h, bg_color, std::move(on_click));
}

lv_obj_t* ShowEndOverlay(lv_obj_t* parent, const char* title, const char* subtitle,
                         std::function<void()> on_restart) {
    lv_obj_t* overlay = lv_obj_create(parent);
    lv_obj_set_pos(overlay, 0, 0);
    lv_obj_set_size(overlay, DISPLAY_WIDTH, DISPLAY_HEIGHT);
    lv_obj_set_style_bg_color(overlay, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(overlay, LV_OPA_70, 0);
    lv_obj_set_style_border_width(overlay, 0, 0);
    lv_obj_set_style_radius(overlay, 0, 0);
    lv_obj_set_style_pad_all(overlay, 0, 0);
    lv_obj_remove_flag(overlay, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* box = lv_obj_create(overlay);
    lv_obj_set_size(box, 210, 130);
    lv_obj_center(box);
    lv_obj_set_style_bg_color(box, lv_color_hex(0x16222B), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 10, 0);
    lv_obj_set_style_border_width(box, 0, 0);
    lv_obj_set_style_pad_all(box, 0, 0);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* t = lv_label_create(box);
    lv_label_set_text(t, title);
    lv_obj_set_style_text_font(t, TextFont(), 0);
    lv_obj_set_style_text_color(t, lv_color_hex(kColorAccent), 0);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 14);

    lv_obj_t* s = lv_label_create(box);
    lv_label_set_text(s, subtitle);
    lv_obj_set_style_text_font(s, TextFont(), 0);
    lv_obj_set_style_text_color(s, lv_color_hex(kColorText), 0);
    lv_obj_set_width(s, 190);
    lv_obj_set_style_text_align(s, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s, LV_ALIGN_CENTER, 0, -6);

    MakeButton(box, "重开", 57, 86, 96, 30, kColorOrange, std::move(on_restart));
    return overlay;
}

}  // namespace game_utils
