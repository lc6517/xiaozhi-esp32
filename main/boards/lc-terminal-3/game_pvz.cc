#include "game_pvz.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <lvgl.h>

#include "game_utils.h"

GamePvz* GamePvz::instance_ = nullptr;

namespace {
constexpr int kFieldX = 25;
constexpr int kFieldY = 62;
constexpr int kCellW = 30;
constexpr int kCellH = 32;
constexpr int kCols = 9;
constexpr int kLanes = 5;
constexpr int kPeaCost = 100;
constexpr int kWallCost = 50;
constexpr float kDt = 0.12f;
constexpr float kZombieSpeed = 22.0f;   // px/s
constexpr float kPeaSpeed = 95.0f;      // px/s
constexpr float kSunFallSpeed = 28.0f;  // px/s

lv_obj_t* MakeSprite(lv_obj_t* parent, int x, int y, int w, int h, uint32_t bg,
                     const char* text) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, 4, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    if (text != nullptr) {
        lv_obj_t* l = lv_label_create(o);
        lv_label_set_text(l, text);
        lv_obj_set_style_text_font(l, game_utils::TextFont(), 0);
        lv_obj_set_style_text_color(l, lv_color_white(), 0);
        lv_obj_center(l);
    }
    return o;
}
}  // namespace

void GamePvz::Start(lv_obj_t* parent, std::function<void()> on_exit) {
    if (instance_ != nullptr) {
        delete instance_;
        instance_ = nullptr;
    }
    instance_ = new GamePvz();
    instance_->on_exit_ = std::move(on_exit);
    instance_->Build(parent);
}

GamePvz::Plant* GamePvz::PlantAt(int lane, int col) {
    for (int i = 0; i < 45; ++i) {
        if (plants_[i].alive && plants_[i].lane == lane && plants_[i].col == col) {
            return &plants_[i];
        }
    }
    return nullptr;
}

void GamePvz::Build(lv_obj_t* parent) {
    parent_ = parent;
    lv_obj_set_style_bg_color(parent_, lv_color_hex(game_utils::kColorBg), 0);
    lv_obj_set_style_bg_opa(parent_, LV_OPA_COVER, 0);

    game_utils::CreateBackButton(parent_, [this]() { Exit(); });
    game_utils::CreateTitle(parent_, "植物僵尸");
    game_utils::MakeButton(parent_, "重开", 254, 4, 62, 28, game_utils::kColorOrange,
                           [this]() { Reset(); });

    sun_label_ = lv_label_create(parent_);
    lv_obj_set_style_text_font(sun_label_, game_utils::TextFont(), 0);
    lv_obj_set_style_text_color(sun_label_, lv_color_hex(0xFFD54F), 0);
    lv_obj_set_pos(sun_label_, 4, 40);

    seed_pea_ = game_utils::MakeButton(parent_, "豌豆 100", 70, 36, 92, 24, 0x2E7D32,
                                       [this]() {
                                           selected_seed_ = (selected_seed_ == 1) ? 0 : 1;
                                           UpdateUI();
                                       });
    lv_obj_set_style_border_color(seed_pea_, lv_color_white(), 0);
    seed_wall_ = game_utils::MakeButton(parent_, "坚果 50", 166, 36, 82, 24, 0x6D4C41,
                                        [this]() {
                                            selected_seed_ = (selected_seed_ == 2) ? 0 : 2;
                                            UpdateUI();
                                        });
    lv_obj_set_style_border_color(seed_wall_, lv_color_white(), 0);

    status_label_ = lv_label_create(parent_);
    lv_obj_set_style_text_font(status_label_, game_utils::TextFont(), 0);
    lv_obj_set_style_text_color(status_label_, lv_color_hex(game_utils::kColorMuted), 0);
    lv_obj_set_pos(status_label_, 4, 226);

    // 草坪 + 可点击格
    lv_obj_t* field = lv_obj_create(parent_);
    lv_obj_set_pos(field, kFieldX, kFieldY);
    lv_obj_set_size(field, kCols * kCellW, kLanes * kCellH);
    lv_obj_set_style_bg_color(field, lv_color_hex(0x142414), 0);
    lv_obj_set_style_bg_opa(field, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(field, 4, 0);
    lv_obj_set_style_border_width(field, 0, 0);
    lv_obj_set_style_pad_all(field, 0, 0);
    lv_obj_remove_flag(field, LV_OBJ_FLAG_SCROLLABLE);

    for (int lane = 0; lane < kLanes; ++lane) {
        for (int col = 0; col < kCols; ++col) {
            lv_obj_t* cell = lv_obj_create(field);
            lv_obj_set_pos(cell, col * kCellW, lane * kCellH);
            lv_obj_set_size(cell, kCellW, kCellH);
            lv_obj_set_style_bg_opa(cell, LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_color(cell, lv_color_hex(0x2A3A2A), 0);
            lv_obj_set_style_border_width(cell, 1, 0);
            lv_obj_set_style_pad_all(cell, 0, 0);
            lv_obj_set_style_radius(cell, 0, 0);
            lv_obj_add_flag(cell, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_remove_flag(cell, LV_OBJ_FLAG_SCROLLABLE);
            int idx = lane * kCols + col;
            lv_obj_set_user_data(cell, reinterpret_cast<void*>(idx));
            lv_obj_add_event_cb(cell, OnCell, LV_EVENT_CLICKED, this);
        }
    }

    timer_ = lv_timer_create(OnTick, 120, this);
    Reset();
}

void GamePvz::Reset() {
    if (overlay_ != nullptr) {
        lv_obj_delete(overlay_);
        overlay_ = nullptr;
    }
    for (int i = 0; i < 45; ++i) {
        if (plants_[i].obj != nullptr) {
            lv_obj_delete(plants_[i].obj);
            plants_[i].obj = nullptr;
        }
        plants_[i].alive = false;
    }
    for (int i = 0; i < 24; ++i) {
        if (zombies_[i].obj != nullptr) {
            lv_obj_delete(zombies_[i].obj);
            zombies_[i].obj = nullptr;
        }
        zombies_[i].alive = false;
    }
    for (int i = 0; i < 48; ++i) {
        if (peas_[i].obj != nullptr) {
            lv_obj_delete(peas_[i].obj);
            peas_[i].obj = nullptr;
        }
        peas_[i].alive = false;
    }
    for (int i = 0; i < 8; ++i) {
        if (suns_[i].obj != nullptr) {
            lv_obj_delete(suns_[i].obj);
            suns_[i].obj = nullptr;
        }
        suns_[i].alive = false;
    }

    sun_ = 75;
    selected_seed_ = 0;
    zombies_spawned_ = 0;
    zombies_killed_ = 0;
    spawn_timer_ = 3.0f;
    sun_timer_ = 6.0f;
    passive_sun_timer_ = 7.0f;
    UpdateUI();
}

void GamePvz::SpawnZombie() {
    for (int i = 0; i < 24; ++i) {
        if (!zombies_[i].alive) {
            int lane = rand() % kLanes;
            int hp = 3 + (zombies_spawned_ >= 6 ? 1 : 0);
            zombies_[i].lane = lane;
            zombies_[i].x = static_cast<float>(kFieldX + kCols * kCellW + 6);
            zombies_[i].hp = hp;
            zombies_[i].eat_cd = 0.0f;
            zombies_[i].eating = false;
            zombies_[i].alive = true;
            zombies_[i].obj = MakeSprite(parent_, static_cast<int>(zombies_[i].x),
                                         kFieldY + lane * kCellH + 1, 24, 30, 0x9E9E9E, "尸");
            ++zombies_spawned_;
            return;
        }
    }
}

void GamePvz::SpawnSun() {
    for (int i = 0; i < 8; ++i) {
        if (!suns_[i].alive) {
            suns_[i].x = static_cast<float>(kFieldX + rand() % (kCols * kCellW - 20));
            suns_[i].y = static_cast<float>(kFieldY - 18);
            suns_[i].life = 8.0f;
            suns_[i].alive = true;
            suns_[i].obj = MakeSprite(parent_, static_cast<int>(suns_[i].x),
                                      static_cast<int>(suns_[i].y), 20, 20, 0xFBC02D, "日");
            lv_obj_set_style_text_color(lv_obj_get_child(suns_[i].obj, 0), lv_color_hex(0x0B1016), 0);
            lv_obj_add_flag(suns_[i].obj, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_user_data(suns_[i].obj, reinterpret_cast<void*>(i));
            lv_obj_add_event_cb(suns_[i].obj, OnSun, LV_EVENT_CLICKED, this);
            return;
        }
    }
}

void GamePvz::CollectSun(int idx) {
    if (idx < 0 || idx >= 8 || !suns_[idx].alive) {
        return;
    }
    sun_ += 25;
    lv_obj_delete(suns_[idx].obj);
    suns_[idx].obj = nullptr;
    suns_[idx].alive = false;
    UpdateUI();
}

void GamePvz::TryPlant(int lane, int col) {
    if (selected_seed_ == 0 || PlantAt(lane, col) != nullptr) {
        return;
    }
    int cost = (selected_seed_ == 1) ? kPeaCost : kWallCost;
    if (sun_ < cost) {
        return;
    }
    for (int i = 0; i < 45; ++i) {
        if (!plants_[i].alive) {
            plants_[i].lane = lane;
            plants_[i].col = col;
            plants_[i].type = selected_seed_;
            plants_[i].hp = (selected_seed_ == 1) ? 3 : 8;
            plants_[i].cd = 0.5f;
            plants_[i].alive = true;
            const char* text = (selected_seed_ == 1) ? "豌" : "坚";
            uint32_t bg = (selected_seed_ == 1) ? 0x2E7D32 : 0x6D4C41;
            plants_[i].obj = MakeSprite(parent_, kFieldX + col * kCellW + 1,
                                        kFieldY + lane * kCellH, 28, kCellH, bg, text);
            sun_ -= cost;
            UpdateUI();
            return;
        }
    }
}

void GamePvz::Tick() {
    // 切到其他屏（如语音唤醒）时暂停后台运算，避免空转与误操作
    if (parent_ != nullptr && lv_obj_get_screen(parent_) != lv_screen_active()) {
        return;
    }
    if (overlay_ != nullptr) {
        return;
    }

    spawn_timer_ -= kDt;
    if (spawn_timer_ <= 0.0f && zombies_spawned_ < kTotal) {
        SpawnZombie();
        spawn_timer_ = (zombies_spawned_ < 4) ? 5.5f : 4.0f;
    }
    passive_sun_timer_ -= kDt;
    if (passive_sun_timer_ <= 0.0f) {
        sun_ += 25;
        passive_sun_timer_ = 7.0f;
        UpdateUI();
    }
    sun_timer_ -= kDt;
    if (sun_timer_ <= 0.0f) {
        SpawnSun();
        sun_timer_ = 9.0f;
    }

    // 豌豆射手射击
    for (int i = 0; i < 45; ++i) {
        if (!plants_[i].alive || plants_[i].type != 1) {
            continue;
        }
        plants_[i].cd -= kDt;
        if (plants_[i].cd > 0.0f) {
            continue;
        }
        bool target = false;
        float plant_right = static_cast<float>(kFieldX + (plants_[i].col + 1) * kCellW);
        for (int j = 0; j < 24; ++j) {
            if (zombies_[j].alive && zombies_[j].lane == plants_[i].lane &&
                zombies_[j].x > plant_right - 6.0f) {
                target = true;
                break;
            }
        }
        if (!target) {
            continue;
        }
        plants_[i].cd = 1.3f;
        for (int k = 0; k < 48; ++k) {
            if (!peas_[k].alive) {
                peas_[k].lane = plants_[i].lane;
                peas_[k].x = plant_right;
                peas_[k].alive = true;
                peas_[k].obj = MakeSprite(parent_, static_cast<int>(peas_[k].x),
                                          kFieldY + plants_[i].lane * kCellH + kCellH / 2 - 4,
                                          10, 8, 0x66BB6A, nullptr);
                break;
            }
        }
    }

    // 豌豆移动与碰撞
    for (int i = 0; i < 48; ++i) {
        if (!peas_[i].alive) {
            continue;
        }
        peas_[i].x += kPeaSpeed * kDt;
        if (peas_[i].x > static_cast<float>(kFieldX + kCols * kCellW + 10)) {
            lv_obj_delete(peas_[i].obj);
            peas_[i].obj = nullptr;
            peas_[i].alive = false;
            continue;
        }
        bool hit = false;
        for (int j = 0; j < 24; ++j) {
            if (!zombies_[j].alive || zombies_[j].lane != peas_[i].lane) {
                continue;
            }
            if (std::fabs(peas_[i].x - zombies_[j].x) < 16.0f) {
                zombies_[j].hp -= 1;
                hit = true;
                if (zombies_[j].hp <= 0) {
                    lv_obj_delete(zombies_[j].obj);
                    zombies_[j].obj = nullptr;
                    zombies_[j].alive = false;
                    ++zombies_killed_;
                    UpdateUI();
                }
                break;
            }
        }
        if (hit) {
            lv_obj_delete(peas_[i].obj);
            peas_[i].obj = nullptr;
            peas_[i].alive = false;
        } else {
            lv_obj_set_pos(peas_[i].obj, static_cast<int>(peas_[i].x),
                           lv_obj_get_y(peas_[i].obj));
        }
    }

    // 僵尸移动 / 啃食
    bool lose = false;
    for (int i = 0; i < 24; ++i) {
        if (!zombies_[i].alive) {
            continue;
        }
        int col = static_cast<int>((zombies_[i].x + 12.0f - kFieldX) / kCellW);
        Plant* plant = nullptr;
        if (col >= 0 && col < kCols) {
            plant = PlantAt(zombies_[i].lane, col);
        }
        if (plant != nullptr) {
            zombies_[i].eating = true;
            zombies_[i].eat_cd -= kDt;
            if (zombies_[i].eat_cd <= 0.0f) {
                zombies_[i].eat_cd = 1.0f;
                plant->hp -= 1;
                if (plant->hp <= 0) {
                    lv_obj_delete(plant->obj);
                    plant->obj = nullptr;
                    plant->alive = false;
                }
            }
        } else {
            zombies_[i].eating = false;
            zombies_[i].x -= kZombieSpeed * kDt;
            if (zombies_[i].x < static_cast<float>(kFieldX)) {
                lose = true;
            }
            lv_obj_set_pos(zombies_[i].obj, static_cast<int>(zombies_[i].x),
                           lv_obj_get_y(zombies_[i].obj));
        }
    }

    // 阳光下落
    for (int i = 0; i < 8; ++i) {
        if (!suns_[i].alive) {
            continue;
        }
        suns_[i].life -= kDt;
        if (suns_[i].y < static_cast<float>(kFieldY + kLanes * kCellH - 22)) {
            suns_[i].y += kSunFallSpeed * kDt;
            lv_obj_set_pos(suns_[i].obj, static_cast<int>(suns_[i].x),
                           static_cast<int>(suns_[i].y));
        }
        if (suns_[i].life <= 0.0f) {
            lv_obj_delete(suns_[i].obj);
            suns_[i].obj = nullptr;
            suns_[i].alive = false;
        }
    }

    if (lose) {
        ShowEnd(false);
        return;
    }
    if (zombies_spawned_ >= kTotal) {
        bool any = false;
        for (int i = 0; i < 24; ++i) {
            if (zombies_[i].alive) {
                any = true;
                break;
            }
        }
        if (!any) {
            ShowEnd(true);
        }
    }
}

void GamePvz::UpdateUI() {
    if (sun_label_ != nullptr) {
        char buf[24];
        std::snprintf(buf, sizeof(buf), "阳光: %d", sun_);
        lv_label_set_text(sun_label_, buf);
    }
    if (status_label_ != nullptr) {
        char buf[32];
        int left = kTotal - zombies_killed_;
        if (left < 0) {
            left = 0;
        }
        std::snprintf(buf, sizeof(buf), "剩余僵尸: %d", left);
        lv_label_set_text(status_label_, buf);
    }
    if (seed_pea_ != nullptr) {
        lv_obj_set_style_border_width(seed_pea_, (selected_seed_ == 1) ? 3 : 0, 0);
    }
    if (seed_wall_ != nullptr) {
        lv_obj_set_style_border_width(seed_wall_, (selected_seed_ == 2) ? 3 : 0, 0);
    }
}

void GamePvz::ShowEnd(bool win) {
    if (overlay_ != nullptr) {
        return;
    }
    overlay_ = game_utils::ShowEndOverlay(parent_, win ? "胜利" : "失败",
                                          win ? "守住了草坪！" : "僵尸攻破了防线",
                                          [this]() { Reset(); });
}

void GamePvz::OnTick(lv_timer_t* timer) {
    auto* self = static_cast<GamePvz*>(lv_timer_get_user_data(timer));
    self->Tick();
}

void GamePvz::OnCell(lv_event_t* event) {
    auto* self = static_cast<GamePvz*>(lv_event_get_user_data(event));
    lv_obj_t* target = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    int idx = reinterpret_cast<intptr_t>(lv_obj_get_user_data(target));
    self->TryPlant(idx / kCols, idx % kCols);
}

void GamePvz::OnSun(lv_event_t* event) {
    auto* self = static_cast<GamePvz*>(lv_event_get_user_data(event));
    lv_obj_t* target = static_cast<lv_obj_t*>(lv_event_get_current_target(event));
    int idx = reinterpret_cast<intptr_t>(lv_obj_get_user_data(target));
    self->CollectSun(idx);
}

void GamePvz::Exit() {
    if (timer_ != nullptr) {
        lv_timer_delete(timer_);
        timer_ = nullptr;
    }
    auto cb = std::move(on_exit_);
    instance_ = nullptr;
    delete this;
    if (cb) {
        cb();
    }
}
