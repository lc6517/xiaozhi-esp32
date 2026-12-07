#include "game_match3.h"

#include <cstdio>
#include <cstdlib>
#include <lvgl.h>

#include "game_utils.h"

GameMatch3* GameMatch3::instance_ = nullptr;

namespace {
constexpr int kCell = 28;
constexpr int kGap = 3;
constexpr int kGridX = 68;
constexpr int kGridY = 42;

struct Gem {
    const char* name;
    uint32_t bg;
    bool dark_text;
};
const Gem kGem[6] = {
    {"红", 0xE53935, false}, {"橙", 0xFF8700, false}, {"黄", 0xFBC02D, true},
    {"绿", 0x4CAF50, false}, {"蓝", 0x2196F3, false}, {"紫", 0x9C27B0, false},
};
}  // namespace

void GameMatch3::Start(lv_obj_t* parent, std::function<void()> on_exit) {
    if (instance_ != nullptr) {
        delete instance_;
        instance_ = nullptr;
    }
    instance_ = new GameMatch3();
    instance_->on_exit_ = std::move(on_exit);
    instance_->Build(parent);
}

void GameMatch3::Build(lv_obj_t* parent) {
    parent_ = parent;
    lv_obj_set_style_bg_color(parent_, lv_color_hex(game_utils::kColorBg), 0);
    lv_obj_set_style_bg_opa(parent_, LV_OPA_COVER, 0);

    game_utils::CreateBackButton(parent_, [this]() { Exit(); });
    game_utils::CreateTitle(parent_, "消消乐");
    game_utils::MakeButton(parent_, "重开", 250, 6, 66, 28, game_utils::kColorOrange,
                           [this]() { Reset(); });

    score_label_ = lv_label_create(parent_);
    lv_label_set_text(score_label_, "分数: 0");
    lv_obj_set_style_text_font(score_label_, game_utils::TextFont(), 0);
    lv_obj_set_style_text_color(score_label_, lv_color_hex(game_utils::kColorAccent), 0);
    lv_obj_set_pos(score_label_, 48, 14);

    for (int i = 0; i < 36; ++i) {
        int r = i / 6;
        int c = i % 6;
        lv_obj_t* cell = lv_obj_create(parent_);
        lv_obj_set_pos(cell, kGridX + c * (kCell + kGap), kGridY + r * (kCell + kGap));
        lv_obj_set_size(cell, kCell, kCell);
        lv_obj_set_style_radius(cell, 4, 0);
        lv_obj_set_style_border_color(cell, lv_color_white(), 0);
        lv_obj_set_style_border_width(cell, 0, 0);
        lv_obj_set_style_pad_all(cell, 0, 0);
        lv_obj_add_flag(cell, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(cell, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t* label = lv_label_create(cell);
        lv_obj_set_style_text_font(label, game_utils::TextFont(), 0);
        lv_obj_center(label);
        lv_obj_set_user_data(cell, reinterpret_cast<void*>(i));
        lv_obj_add_event_cb(cell, OnCell, LV_EVENT_CLICKED, this);
        cell_objs_[i] = cell;
        cell_labels_[i] = label;
    }

    Reset();
}

void GameMatch3::Reset() {
    if (overlay_ != nullptr) {
        lv_obj_delete(overlay_);
        overlay_ = nullptr;
    }
    score_ = 0;
    moves_ = 0;
    selected_ = -1;

    // 贪心初始化，保证初始没有三连
    for (int r = 0; r < 6; ++r) {
        for (int c = 0; c < 6; ++c) {
            int v;
            do {
                v = rand() % 6;
            } while ((c >= 2 && board_[r][c - 1] == v && board_[r][c - 2] == v) ||
                     (r >= 2 && board_[r - 1][c] == v && board_[r - 2][c] == v));
            board_[r][c] = v;
        }
    }
    AddScore(0);
    Render();
}

void GameMatch3::Render() {
    for (int i = 0; i < 36; ++i) {
        int r = i / 6;
        int c = i % 6;
        int v = board_[r][c];
        const Gem& gem = kGem[v];
        lv_obj_set_style_bg_color(cell_objs_[i], lv_color_hex(gem.bg), 0);
        lv_obj_set_style_bg_opa(cell_objs_[i], LV_OPA_COVER, 0);
        lv_label_set_text(cell_labels_[i], gem.name);
        lv_obj_set_style_text_color(cell_labels_[i],
                                     lv_color_hex(gem.dark_text ? 0x0B1016 : 0xFFFFFF), 0);
        lv_obj_set_style_border_width(cell_objs_[i], (i == selected_) ? 3 : 0, 0);
    }
}

void GameMatch3::AddScore(int n) {
    score_ += n * 10;
    if (score_label_ != nullptr) {
        char buf[24];
        std::snprintf(buf, sizeof(buf), "分数: %d", score_);
        lv_label_set_text(score_label_, buf);
    }
}

bool GameMatch3::FindMatches(bool mark[6][6]) {
    for (int r = 0; r < 6; ++r) {
        for (int c = 0; c < 6; ++c) {
            mark[r][c] = false;
        }
    }
    bool any = false;
    for (int r = 0; r < 6; ++r) {
        int c = 0;
        while (c < 6) {
            int v = board_[r][c];
            if (v < 0) {
                ++c;
                continue;
            }
            int end = c + 1;
            while (end < 6 && board_[r][end] == v) {
                ++end;
            }
            if (end - c >= 3) {
                for (int k = c; k < end; ++k) {
                    mark[r][k] = true;
                }
                any = true;
            }
            c = end;
        }
    }
    for (int c = 0; c < 6; ++c) {
        int r = 0;
        while (r < 6) {
            int v = board_[r][c];
            if (v < 0) {
                ++r;
                continue;
            }
            int end = r + 1;
            while (end < 6 && board_[end][c] == v) {
                ++end;
            }
            if (end - r >= 3) {
                for (int k = r; k < end; ++k) {
                    mark[k][c] = true;
                }
                any = true;
            }
            r = end;
        }
    }
    return any;
}

void GameMatch3::ClearAndRefill() {
    bool mark[6][6];
    while (FindMatches(mark)) {
        int cleared = 0;
        for (int r = 0; r < 6; ++r) {
            for (int c = 0; c < 6; ++c) {
                if (mark[r][c]) {
                    board_[r][c] = -1;
                    ++cleared;
                }
            }
        }
        AddScore(cleared);

        for (int c = 0; c < 6; ++c) {
            int stack[6];
            int n = 0;
            for (int r = 5; r >= 0; --r) {
                if (board_[r][c] >= 0) {
                    stack[n++] = board_[r][c];
                }
            }
            for (int r = 5; r >= 0; --r) {
                board_[r][c] = (n > 0) ? stack[--n] : (rand() % 6);
            }
        }
    }
}

void GameMatch3::OnCell(lv_event_t* event) {
    auto* self = static_cast<GameMatch3*>(lv_event_get_user_data(event));
    lv_obj_t* target = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    int idx = reinterpret_cast<intptr_t>(lv_obj_get_user_data(target));
    self->OnCellClicked(idx);
}

void GameMatch3::OnCellClicked(int idx) {
    if (overlay_ != nullptr || idx < 0 || idx >= 36) {
        return;
    }
    if (selected_ < 0) {
        selected_ = idx;
        Render();
        return;
    }
    if (selected_ == idx) {
        selected_ = -1;
        Render();
        return;
    }
    int r1 = selected_ / 6;
    int c1 = selected_ % 6;
    int r2 = idx / 6;
    int c2 = idx % 6;
    if (abs(r1 - r2) + abs(c1 - c2) == 1) {
        int tmp = board_[r1][c1];
        board_[r1][c1] = board_[r2][c2];
        board_[r2][c2] = tmp;
        bool mark[6][6];
        if (FindMatches(mark)) {
            ++moves_;
            ClearAndRefill();
        } else {
            board_[r2][c2] = board_[r1][c1];
            board_[r1][c1] = tmp;
        }
        selected_ = -1;
    } else {
        selected_ = idx;
    }
    Render();
}

void GameMatch3::Exit() {
    auto cb = std::move(on_exit_);
    instance_ = nullptr;
    delete this;
    if (cb) {
        cb();
    }
}
