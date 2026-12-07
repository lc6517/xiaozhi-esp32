#ifndef LC_GAME_MATCH3_H
#define LC_GAME_MATCH3_H

#include <functional>
#include <lvgl.h>

// 消消乐：6x6 彩格，点选两个相邻格交换，连成 3 个及以上同色即消除并下落补充，可连击。
class GameMatch3 {
public:
    static void Start(lv_obj_t* parent, std::function<void()> on_exit);

private:
    static GameMatch3* instance_;

    void Build(lv_obj_t* parent);
    void Reset();
    void Render();
    void OnCellClicked(int idx);
    bool FindMatches(bool mark[6][6]);
    void ClearAndRefill();
    void AddScore(int n);
    void Exit();

    static void OnCell(lv_event_t* event);

    lv_obj_t* parent_ = nullptr;
    std::function<void()> on_exit_;
    lv_obj_t* cell_objs_[36] = {};
    lv_obj_t* cell_labels_[36] = {};
    lv_obj_t* score_label_ = nullptr;
    lv_obj_t* overlay_ = nullptr;
    int board_[6][6] = {};
    int selected_ = -1;
    int score_ = 0;
    int moves_ = 0;
};

#endif  // LC_GAME_MATCH3_H
