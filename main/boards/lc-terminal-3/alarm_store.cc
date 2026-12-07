#include "alarm_store.h"

#include <esp_log.h>
#include <nvs.h>

#include <cstring>

#define TAG "AlarmStore"

namespace {
constexpr char kNamespace[] = "lc_alarm";
constexpr char kKey[] = "list";
}  // namespace

void AlarmStore::Load()
{
    static const AlarmItem kDefaults[kAlarmMax] = {
        {7, 0, 0, 0}, {7, 30, 0, 0}, {8, 0, 0, 0}, {8, 30, 0, 0},
        {12, 0, 0, 0}, {18, 0, 0, 0}, {21, 0, 0, 0}, {22, 30, 0, 0},
    };
    std::memcpy(items_, kDefaults, sizeof(items_));

    nvs_handle_t handle = 0;
    if (nvs_open(kNamespace, NVS_READONLY, &handle) != ESP_OK) {
        ESP_LOGI(TAG, "no saved alarms, using defaults");
        return;
    }

    size_t length = sizeof(items_);
    esp_err_t err = nvs_get_blob(handle, kKey, items_, &length);
    nvs_close(handle);

    if (err != ESP_OK || length != sizeof(items_)) {
        std::memcpy(items_, kDefaults, sizeof(items_));
        ESP_LOGI(TAG, "alarm blob invalid (err=%d len=%u), using defaults", err,
                 static_cast<unsigned>(length));
        return;
    }

    for (int i = 0; i < kAlarmMax; ++i) {
        if (items_[i].hour > 23) items_[i].hour = 0;
        if (items_[i].minute > 59) items_[i].minute = 0;
        items_[i].enabled = items_[i].enabled ? 1 : 0;
    }
}

void AlarmStore::Save()
{
    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(kNamespace, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %d", err);
        return;
    }

    err = nvs_set_blob(handle, kKey, items_, sizeof(items_));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "save alarms failed: %d", err);
    }
}
