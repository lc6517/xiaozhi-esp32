#include "game_yang.h"

#include <cstdlib>
#include <lvgl.h>

#include "game_utils.h"

GameYang* GameYang::instance_ = nullptr;

namespace {
constexpr int kTileSize = 44;
constexpr int kTileGap = 4;
constexpr int kGridX = 18;
constexpr int kGridY = 48;
constexpr int kSlotSize = 36;
constexpr int kSlotGap = 3;
constexpr int kSlotX = 25;
constexpr int kSlotY = 196;

struct Sym {
    const char* name;
    uint32_t bg;
    bool dark_text;
};
const Sym kSym[6] = {
    {"红", 0xE53935, false}, {"橙", 0xFF8700, false}, {"黄", 0xFBC02D, true},
    {"绿", 0x4CAF50, false}, {"蓝", 0x2196F3, false},  {"紫", 0x9C27B0, false},
};
}  // namespace

void GameYang::Start(lv_obj_t* parent, std::function<void()> on_exit) {
    if (instance_ != nullptr) {
        delete instance_;
        instance_ = nullptr;
    }
    instance_ = new GameYang();
    instance_->on_exit_ = std::move(on_exit);
    instance_->Build(parent);
}

void GameYang::Build(lv_obj_t* parent) {
    parent_ = parent;
    lv_obj_set_style_bg_color(parent_, lv_color_hex(game_utils::kColorBg), 0);
    lv_obj_set_style_bg_opa(parent_, LV_OPA_COVER, 0);

    game_utils::CreateBackButton(parent_, [this]() { Exit(); });
    game_utils::CreateTitle(parent_, "羊了个羊");
    game_utils::MakeButton(parent_, "重开", 260, 6, 56, 30, game_utils::kColorOrange,
                           [this]() { Reset(); });

    for (int i = 0; i < 18; ++i) {
        int row = i / 6;
        int col = i % 6;
        lv_obj_t* tile = lv_obj_create(parent_);
        lv_obj_set_pos(tile, kGridX + col * (kTileSize + kTileGap),
                       kGridY + row * (kTileSize + kTileGap));
        lv_obj_set_size(tile, kTileSize, kTileSize);
        lv_obj_set_style_radius(tile, 6, 0);
        lv_obj_set_style_border_width(tile, 0, 0);
        lv_obj_set_style_pad_all(tile, 0, 0);
        lv_obj_add_flag(tile, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(tile, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t* label = lv_label_create(tile);
        lv_obj_set_style_text_font(label, game_utils::TextFont(), 0);
        lv_obj_center(label);
        lv_obj_set_user_data(tile, reinterpret_cast<void*>(i));
        lv_obj_add_event_cb(tile, OnTile, LV_EVENT_CLICKED, this);
        tile_objs_[i] = tile;
        tile_labels_[i] = label;
    }

    for (int i = 0; i < 7; ++i) {
        lv_obj_t* slot = lv_obj_create(parent_);
        lv_obj_set_pos(slot, kSlotX + i * (kSlotSize + kSlotGap), kSlotY);
        lv_obj_set_size(slot, kSlotSize, kSlotSize);
        lv_obj_set_style_bg_color(slot, lv_color_hex(0x16222B), 0);
        lv_obj_set_style_bg_opa(slot, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(slot, 6, 0);
        lv_obj_set_style_border_width(slot, 0, 0);
        lv_obj_set_style_pad_all(slot, 0, 0);
        lv_obj_remove_flag(slot, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t* label = lv_label_create(slot);
        lv_obj_set_style_text_font(label, game_utils::TextFont(), 0);
        lv_obj_center(label);
        slot_objs_[i] = slot;
        slot_labels_[i] = label;
    }

    Reset();
}

void GameYang::Reset() {
    if (overlay_ != nullptr) {
        lv_obj_delete(overlay_);
        overlay_ = nullptr;
    }
    state_ = 0;

    int deck[18];
    for (int s = 0; s < 6; ++s) {
        for (int k = 0; k < 3; ++k) {
            deck[s * 3 + k] = s;
        }
    }
    for (int i = 17; i > 0; --i) {
        int j = rand() % (i + 1);
        int tmp = deck[i];
        deck[i] = deck[j];
        deck[j] = tmp;
    }
    for (int i = 0; i < 18; ++i) {
        tile_sym_[i] = deck[i];
        tile_removed_[i] = false;
    }
    for (int i = 0; i < 7; ++i) {
        slots_[i] = -1;
    }
    Render();
}

void GameYang::Render() {
    for (int i = 0; i < 18; ++i) {
        if (tile_removed_[i]) {
            lv_obj_add_flag(tile_objs_[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_remove_flag(tile_objs_[i], LV_OBJ_FLAG_HIDDEN);
        const Sym& sym = kSym[tile_sym_[i]];
        lv_obj_set_style_bg_color(tile_objs_[i], lv_color_hex(sym.bg), 0);
        lv_obj_set_style_bg_opa(tile_objs_[i], LV_OPA_COVER, 0);
        lv_label_set_text(tile_labels_[i], sym.name);
        lv_obj_set_style_text_color(tile_labels_[i],
                                     lv_color_hex(sym.dark_text ? 0x0B1016 : 0xFFFFFF), 0);
    }
    for (int i = 0; i < 7; ++i) {
        RenderSlot(i);
    }
}

void GameYang::RenderSlot(int i) {
    if (slots_[i] < 0) {
        lv_obj_set_style_bg_color(slot_objs_[i], lv_color_hex(0x16222B), 0);
        lv_label_set_text(slot_labels_[i], "");
        return;
    }
    const Sym& sym = kSym[slots_[i]];
    lv_obj_set_style_bg_color(slot_objs_[i], lv_color_hex(sym.bg), 0);
    lv_label_set_text(slot_labels_[i], sym.name);
    lv_obj_set_style_text_color(slot_labels_[i],
                                 lv_color_hex(sym.dark_text ? 0x0B1016 : 0xFFFFFF), 0);
}

void GameYang::OnTile(lv_event_t* event) {
    auto* self = static_cast<GameYang*>(lv_event_get_user_data(event));
    lv_obj_t* target = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    int idx = reinterpret_cast<intptr_t>(lv_obj_get_user_data(target));
    self->OnTileClicked(idx);
}

void GameYang::OnTileClicked(int idx) {
    if (state_ != 0 || idx < 0 || idx >= 18 || tile_removed_[idx]) {
        return;
    }
    int empty = -1;
    for (int i = 0; i < 7; ++i) {
        if (slots_[i] < 0) {
            empty = i;
            break;
        }
    }
    if (empty < 0) {
        return;
    }
    tile_removed_[idx] = true;
    slots_[empty] = tile_sym_[idx];
    lv_obj_add_flag(tile_objs_[idx], LV_OBJ_FLAG_HIDDEN);
    RenderSlot(empty);

    CollapseMatches();
    CheckEnd();
}

void GameYang::CollapseMatches() {
    bool changed = true;
    while (changed) {
        changed = false;
        int count[6] = {0, 0, 0, 0, 0, 0};
        for (int i = 0; i < 7; ++i) {
            if (slots_[i] >= 0) {
                ++count[slots_[i]];
            }
        }
        int sym = -1;
        for (int s = 0; s < 6; ++s) {
            if (count[s] >= 3) {
                sym = s;
                break;
            }
        }
        if (sym < 0) {
            break;
        }
        int removed = 0;
        for (int i = 0; i < 7 && removed < 3; ++i) {
            if (slots_[i] == sym) {
                slots_[i] = -1;
                ++removed;
            }
        }
        int tmp[7];
        int p = 0;
        for (int i = 0; i < 7; ++i) {
            if (slots_[i] >= 0) {
                tmp[p++] = slots_[i];
            }
        }
        for (int i = 0; i < 7; ++i) {
            slots_[i] = (i < p) ? tmp[i] : -1;
        }
        changed = true;
    }
    for (int i = 0; i < 7; ++i) {
        RenderSlot(i);
    }
}

void GameYang::CheckEnd() {
    bool all_removed = true;
    for (int i = 0; i < 18; ++i) {
        if (!tile_removed_[i]) {
            all_removed = false;
            break;
        }
    }
    bool slots_empty = true;
    for (int i = 0; i < 7; ++i) {
        if (slots_[i] >= 0) {
            slots_empty = false;
            break;
        }
    }
    if (all_removed && slots_empty) {
        state_ = 1;
        overlay_ = game_utils::ShowEndOverlay(parent_, "胜利", "全部消除，太棒了！",
                                              [this]() { Reset(); });
        return;
    }
    if (!slots_empty) {
        bool full = true;
        for (int i = 0; i < 7; ++i) {
            if (slots_[i] < 0) {
                full = false;
                break;
            }
        }
        if (full) {
            state_ = 2;
            overlay_ = game_utils::ShowEndOverlay(parent_, "失败", "卡槽已满",
                                                  [this]() { Reset(); });
        }
    }
}

void GameYang::Exit() {
    auto cb = std::move(on_exit_);
    instance_ = nullptr;
    delete this;
    if (cb) {
        cb();
    }
}
