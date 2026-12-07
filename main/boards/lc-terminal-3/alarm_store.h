#ifndef LC_ALARM_STORE_H
#define LC_ALARM_STORE_H

#include <cstdint>

constexpr int kAlarmMax = 8;

struct AlarmItem {
    uint8_t hour;
    uint8_t minute;
    uint8_t enabled;
    uint8_t reserved;
};

class AlarmStore {
public:
    void Load();
    void Save();

    AlarmItem& at(int index) { return items_[index]; }
    const AlarmItem& at(int index) const { return items_[index]; }
    int Count() const { return kAlarmMax; }

private:
    AlarmItem items_[kAlarmMax]{};
};

#endif  // LC_ALARM_STORE_H
