#ifndef LC_GAME_PVZ_H
#define LC_GAME_PVZ_H

#include <functional>
#include <lvgl.h>

// 植物大战僵尸简化版：5 路 × 9 格草坪，阳光资源，可种豌豆射手 / 坚果墙，
// 僵尸从右侧生成向左推进，豌豆射手发射豌豆攻击，坚果墙阻挡。僵尸到左边即失败，
// 消灭全部 12 只僵尸即胜利。
class GamePvz {
public:
    static void Start(lv_obj_t* parent, std::function<void()> on_exit);

private:
    static GamePvz* instance_;

    struct Plant {
        int lane;
        int col;
        int type;  // 1 豌豆射手 2 坚果墙
        int hp;
        float cd;
        bool alive;
        lv_obj_t* obj;
    };
    struct Zombie {
        int lane;
        float x;
        int hp;
        float eat_cd;
        bool eating;
        bool alive;
        lv_obj_t* obj;
    };
    struct Pea {
        int lane;
        float x;
        bool alive;
        lv_obj_t* obj;
    };
    struct Sun {
        float x;
        float y;
        float life;
        bool alive;
        lv_obj_t* obj;
    };

    void Build(lv_obj_t* parent);
    void Reset();
    void Tick();
    void TryPlant(int lane, int col);
    void SpawnZombie();
    void SpawnSun();
    void CollectSun(int idx);
    void UpdateUI();
    void ShowEnd(bool win);
    Plant* PlantAt(int lane, int col);
    void Exit();

    static void OnTick(lv_timer_t* timer);
    static void OnCell(lv_event_t* event);
    static void OnSun(lv_event_t* event);

    lv_obj_t* parent_ = nullptr;
    std::function<void()> on_exit_;
    lv_obj_t* sun_label_ = nullptr;
    lv_obj_t* status_label_ = nullptr;
    lv_obj_t* seed_pea_ = nullptr;
    lv_obj_t* seed_wall_ = nullptr;
    lv_timer_t* timer_ = nullptr;
    lv_obj_t* overlay_ = nullptr;

    Plant plants_[45] = {};
    Zombie zombies_[24] = {};
    Pea peas_[48] = {};
    Sun suns_[8] = {};

    int sun_ = 75;
    int selected_seed_ = 0;  // 0 无 1 豌豆 2 坚果
    int zombies_spawned_ = 0;
    int zombies_killed_ = 0;
    float spawn_timer_ = 3.0f;
    float sun_timer_ = 6.0f;
    float passive_sun_timer_ = 7.0f;

    static constexpr int kTotal = 12;
};

#endif  // LC_GAME_PVZ_H
