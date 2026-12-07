#ifndef LC_GAME_2048_H
#define LC_GAME_2048_H

#include <functional>
#include <lvgl.h>

// 2048：4x4 滑动合并。支持触摸滑动 + 屏幕方向键。
class Game2048 {
public:
    static void Start(lv_obj_t* parent, std::function<void()> on_exit);

private:
    static Game2048* instance_;

    void Build(lv_obj_t* parent);
    void Reset();
    void AddRandomTile();
    void Render();
    void UpdateScore();
    void Move(int dir);  // 0上 1右 2下 3左
    bool IsGameOver();
    void ShowGameOver();
    void Exit();

    static void CellIndex(int dir, int line, int i, int& r, int& c);
    static void OnSwipePress(lv_event_t* event);
    static void OnSwipeRelease(lv_event_t* event);

    lv_obj_t* parent_ = nullptr;
    std::function<void()> on_exit_;
    lv_obj_t* cells_[4][4] = {};
    lv_obj_t* labels_[4][4] = {};
    lv_obj_t* score_label_ = nullptr;
    lv_obj_t* overlay_ = nullptr;
    int board_[4][4] = {};
    int score_ = 0;
    bool pressed_ = false;
    lv_point_t press_start_ = {};
};

#endif  // LC_GAME_2048_H
