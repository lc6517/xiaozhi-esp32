#ifndef LC_GAME_YANG_H
#define LC_GAME_YANG_H

#include <functional>
#include <lvgl.h>

// 羊了个羊简化版：6 种图案各 3 张共 18 张牌。点牌移入底部 7 格卡槽，
// 卡槽中凑齐 3 张相同即消除；卡槽填满 7 格仍未消除则失败，清空牌堆则胜利。
class GameYang {
public:
    static void Start(lv_obj_t* parent, std::function<void()> on_exit);

private:
    static GameYang* instance_;

    void Build(lv_obj_t* parent);
    void Reset();
    void Render();
    void RenderSlot(int i);
    void OnTileClicked(int idx);
    void CollapseMatches();
    void CheckEnd();
    void Exit();

    static void OnTile(lv_event_t* event);

    lv_obj_t* parent_ = nullptr;
    std::function<void()> on_exit_;
    lv_obj_t* tile_objs_[18] = {};
    lv_obj_t* tile_labels_[18] = {};
    bool tile_removed_[18] = {};
    int tile_sym_[18] = {};
    int slots_[7] = {};  // -1 空，0..5 图案
    lv_obj_t* slot_objs_[7] = {};
    lv_obj_t* slot_labels_[7] = {};
    lv_obj_t* overlay_ = nullptr;
    int state_ = 0;  // 0 进行中 1 胜利 2 失败
};

#endif  // LC_GAME_YANG_H
