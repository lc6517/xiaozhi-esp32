#include "game_2048.h"

#include <cstdio>
#include <cstdlib>
#include <lvgl.h>

#include "game_utils.h"

Game2048* Game2048::instance_ = nullptr;

namespace {
constexpr int kCell = 40;
constexpr int kGap = 4;
constexpr int kGridX = 74;
constexpr int kGridY = 36;
constexpr int kSwipeThreshold = 20;

uint32_t TileBg(int v) {
    switch (v) {
        case 2: return 0xD6E4F0;
        case 4: return 0xADD8E6;
        case 8: return 0x5FC4C9;
        case 16: return 0x4FA3D8;
        case 32: return 0x6C8EEF;
        case 64: return 0x9B7CF0;
        case 128: return 0xC77DF0;
        case 256: return 0xE581B0;
        case 512: return 0xF0A07C;
        case 1024: return 0xFFB74D;
        case 2048: return 0xFF8700;
        default: return 0x791414;
    }
}

bool TileDarkText(int v) {
    return v <= 4;
}
}  // namespace

void Game2048::Start(lv_obj_t* parent, std::function<void()> on_exit) {
    if (instance_ != nullptr) {
        delete instance_;
        instance_ = nullptr;
    }
    instance_ = new Game2048();
    instance_->on_exit_ = std::move(on_exit);
    instance_->Build(parent);
}

void Game2048::CellIndex(int dir, int line, int i, int& r, int& c) {
    switch (dir) {
        case 0:  // 上：按列取，从上到下
            r = i; c = line; break;
        case 1:  // 右：按行取，从右到左
            r = line; c = 3 - i; break;
        case 2:  // 下：按列取，从下到上
            r = 3 - i; c = line; break;
        default:  // 左：按行取，从左到右
            r = line; c = i; break;
    }
}

void Game2048::Build(lv_obj_t* parent) {
    parent_ = parent;
    lv_obj_set_style_bg_color(parent_, lv_color_hex(game_utils::kColorBg), 0);
    lv_obj_set_style_bg_opa(parent_, LV_OPA_COVER, 0);

    game_utils::CreateBackButton(parent_, [this]() { Exit(); });
    game_utils::CreateTitle(parent_, "2048");

    score_label_ = lv_label_create(parent_);
    lv_label_set_text(score_label_, "分数: 0");
    lv_obj_set_style_text_font(score_label_, game_utils::TextFont(), 0);
    lv_obj_set_style_text_color(score_label_, lv_color_hex(game_utils::kColorAccent), 0);
    lv_obj_align(score_label_, LV_ALIGN_TOP_RIGHT, -10, 10);

    // 棋盘容器
    lv_obj_t* board = lv_obj_create(parent_);
    lv_obj_set_pos(board, kGridX, kGridY);
    lv_obj_set_size(board, 4 * kCell + 3 * kGap, 4 * kCell + 3 * kGap);
    lv_obj_set_style_bg_color(board, lv_color_hex(0x16222B), 0);
    lv_obj_set_style_bg_opa(board, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(board, 6, 0);
    lv_obj_set_style_border_width(board, 0, 0);
    lv_obj_set_style_pad_all(board, 0, 0);
    lv_obj_remove_flag(board, LV_OBJ_FLAG_SCROLLABLE);

    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            lv_obj_t* cell = lv_obj_create(board);
            lv_obj_set_pos(cell, c * (kCell + kGap), r * (kCell + kGap));
            lv_obj_set_size(cell, kCell, kCell);
            lv_obj_set_style_bg_color(cell, lv_color_hex(0x2A3A48), 0);
            lv_obj_set_style_bg_opa(cell, LV_OPA_COVER, 0);
            lv_obj_set_style_radius(cell, 4, 0);
            lv_obj_set_style_border_width(cell, 0, 0);
            lv_obj_remove_flag(cell, LV_OBJ_FLAG_SCROLLABLE);

            lv_obj_t* label = lv_label_create(cell);
            lv_obj_set_style_text_font(label, game_utils::TextFont(), 0);
            lv_obj_center(label);
            cells_[r][c] = cell;
            labels_[r][c] = label;
        }
    }

    // 方向键 + 重开
    game_utils::MakeButton(parent_, "上", 8, 214, 44, 24, [this]() { Move(0); });
    game_utils::MakeButton(parent_, "左", 56, 214, 44, 24, [this]() { Move(3); });
    game_utils::MakeButton(parent_, "下", 104, 214, 44, 24, [this]() { Move(2); });
    game_utils::MakeButton(parent_, "右", 152, 214, 44, 24, [this]() { Move(1); });
    game_utils::MakeButton(parent_, "重开", 208, 214, 100, 24, game_utils::kColorOrange,
                           [this]() { Reset(); });

    // 滑动：在整个父对象上监听按下/抬起
    lv_obj_add_event_cb(parent_, OnSwipePress, LV_EVENT_PRESSED, this);
    lv_obj_add_event_cb(parent_, OnSwipeRelease, LV_EVENT_RELEASED, this);

    Reset();
}

void Game2048::Reset() {
    if (overlay_ != nullptr) {
        lv_obj_delete(overlay_);
        overlay_ = nullptr;
    }
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            board_[r][c] = 0;
        }
    }
    score_ = 0;
    AddRandomTile();
    AddRandomTile();
    Render();
    UpdateScore();
}

void Game2048::AddRandomTile() {
    int empty[16][2];
    int count = 0;
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            if (board_[r][c] == 0) {
                empty[count][0] = r;
                empty[count][1] = c;
                ++count;
            }
        }
    }
    if (count == 0) {
        return;
    }
    int idx = rand() % count;
    board_[empty[idx][0]][empty[idx][1]] = (rand() % 10 == 0) ? 4 : 2;
}

void Game2048::Render() {
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            int v = board_[r][c];
            if (v == 0) {
                lv_label_set_text(labels_[r][c], "");
                lv_obj_set_style_bg_color(cells_[r][c], lv_color_hex(0x2A3A48), 0);
            } else {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "%d", v);
                lv_label_set_text(labels_[r][c], buf);
                lv_obj_set_style_bg_color(cells_[r][c], lv_color_hex(TileBg(v)), 0);
                lv_obj_set_style_text_color(labels_[r][c],
                                             lv_color_hex(TileDarkText(v) ? 0x0B1016 : 0xFFFFFF),
                                             0);
            }
        }
    }
}

void Game2048::UpdateScore() {
    if (score_label_ == nullptr) {
        return;
    }
    char buf[24];
    std::snprintf(buf, sizeof(buf), "分数: %d", score_);
    lv_label_set_text(score_label_, buf);
}

void Game2048::Move(int dir) {
    bool moved = false;
    for (int line = 0; line < 4; ++line) {
        int vals[4];
        for (int i = 0; i < 4; ++i) {
            int r, c;
            CellIndex(dir, line, i, r, c);
            vals[i] = board_[r][c];
        }

        int out[4] = {0, 0, 0, 0};
        int pos = 0;
        int prev = 0;
        for (int i = 0; i < 4; ++i) {
            if (vals[i] == 0) {
                continue;
            }
            if (prev == vals[i]) {
                out[pos - 1] *= 2;
                score_ += out[pos - 1];
                prev = 0;
                moved = true;
            } else {
                out[pos++] = vals[i];
                prev = vals[i];
            }
        }

        for (int i = 0; i < 4; ++i) {
            int r, c;
            CellIndex(dir, line, i, r, c);
            if (board_[r][c] != out[i]) {
                moved = true;
            }
            board_[r][c] = out[i];
        }
    }

    if (moved) {
        AddRandomTile();
        Render();
        UpdateScore();
        if (IsGameOver()) {
            ShowGameOver();
        }
    }
}

bool Game2048::IsGameOver() {
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            if (board_[r][c] == 0) {
                return false;
            }
            if (c + 1 < 4 && board_[r][c] == board_[r][c + 1]) {
                return false;
            }
            if (r + 1 < 4 && board_[r][c] == board_[r + 1][c]) {
                return false;
            }
        }
    }
    return true;
}

void Game2048::ShowGameOver() {
    if (overlay_ != nullptr) {
        return;
    }
    overlay_ = lv_obj_create(parent_);
    lv_obj_set_pos(overlay_, 0, 0);
    lv_obj_set_size(overlay_, 320, 240);
    lv_obj_set_style_bg_color(overlay_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(overlay_, LV_OPA_70, 0);
    lv_obj_set_style_border_width(overlay_, 0, 0);
    lv_obj_set_style_radius(overlay_, 0, 0);
    lv_obj_remove_flag(overlay_, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* box = lv_obj_create(overlay_);
    lv_obj_set_size(box, 200, 110);
    lv_obj_center(box);
    lv_obj_set_style_bg_color(box, lv_color_hex(0x16222B), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 10, 0);
    lv_obj_set_style_border_width(box, 0, 0);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* title = lv_label_create(box);
    lv_label_set_text(title, "游戏结束");
    lv_obj_set_style_text_font(title, game_utils::TextFont(), 0);
    lv_obj_set_style_text_color(title, lv_color_hex(game_utils::kColorAccent), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 12);

    char buf[24];
    std::snprintf(buf, sizeof(buf), "分数: %d", score_);
    lv_obj_t* score = lv_label_create(box);
    lv_label_set_text(score, buf);
    lv_obj_set_style_text_font(score, game_utils::TextFont(), 0);
    lv_obj_set_style_text_color(score, lv_color_hex(game_utils::kColorText), 0);
    lv_obj_align(score, LV_ALIGN_CENTER, 0, 0);

    game_utils::MakeButton(box, "重开", 52, 70, 96, 28, game_utils::kColorOrange,
                           [this]() { Reset(); });
}

void Game2048::OnSwipePress(lv_event_t* event) {
    auto* self = static_cast<Game2048*>(lv_event_get_user_data(event));
    if (self->overlay_ != nullptr) {
        return;
    }
    lv_indev_t* indev = lv_indev_active();
    if (indev != nullptr) {
        lv_indev_get_point(indev, &self->press_start_);
        self->pressed_ = true;
    }
}

void Game2048::OnSwipeRelease(lv_event_t* event) {
    auto* self = static_cast<Game2048*>(lv_event_get_user_data(event));
    if (!self->pressed_) {
        return;
    }
    self->pressed_ = false;
    if (self->overlay_ != nullptr) {
        return;
    }
    lv_indev_t* indev = lv_indev_active();
    if (indev == nullptr) {
        return;
    }
    lv_point_t end;
    lv_indev_get_point(indev, &end);
    int dx = end.x - self->press_start_.x;
    int dy = end.y - self->press_start_.y;
    if (abs(dx) < kSwipeThreshold && abs(dy) < kSwipeThreshold) {
        return;
    }
    if (abs(dx) > abs(dy)) {
        self->Move(dx > 0 ? 1 : 3);
    } else {
        self->Move(dy > 0 ? 2 : 0);
    }
}

void Game2048::Exit() {
    auto cb = std::move(on_exit_);
    instance_ = nullptr;
    delete this;
    if (cb) {
        cb();
    }
}
