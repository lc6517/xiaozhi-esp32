#include "weather_service.h"

#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_log.h>

#include <cJSON.h>

#include <cstring>

#include "config.h"

#define TAG "Weather"

namespace {
constexpr char kApiBase[] = "https://api.seniverse.com/v3/weather/";
constexpr int kForecastDays = 3;

std::string HttpGet(const std::string& url, int* status_out)
{
    *status_out = 0;

    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.timeout_ms = 15000;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.buffer_size = 2048;

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == nullptr) {
        return {};
    }

    esp_http_client_set_header(client, "Accept", "application/json");

    std::string body;
    esp_err_t err = esp_http_client_open(client, 0);
    if (err == ESP_OK) {
        esp_http_client_fetch_headers(client);
        *status_out = esp_http_client_get_status_code(client);

        char buffer[256];
        while (true) {
            int read = esp_http_client_read(client, buffer, sizeof(buffer));
            if (read <= 0) {
                break;
            }
            body.append(buffer, read);
            if (body.size() > 4096) {
                break;
            }
        }
        esp_http_client_close(client);
    } else {
        ESP_LOGW(TAG, "open failed: %s", esp_err_to_name(err));
    }

    esp_http_client_cleanup(client);
    return body;
}

void ParseDaily(cJSON* first, WeatherInfo& info)
{
    cJSON* daily = first ? cJSON_GetObjectItem(first, "daily") : nullptr;
    if (!cJSON_IsArray(daily)) {
        return;
    }

    const int count = cJSON_GetArraySize(daily);
    for (int i = 0; i < count && i < kForecastDays; ++i) {
        cJSON* item = cJSON_GetArrayItem(daily, i);
        if (item == nullptr) {
            break;
        }
        DailyWeather day;
        cJSON* text_day = cJSON_GetObjectItem(item, "text_day");
        cJSON* low = cJSON_GetObjectItem(item, "low");
        cJSON* high = cJSON_GetObjectItem(item, "high");
        cJSON* precip = cJSON_GetObjectItem(item, "precip");
        if (cJSON_IsString(text_day)) day.text_day = text_day->valuestring;
        if (cJSON_IsString(low)) day.low = low->valuestring;
        if (cJSON_IsString(high)) day.high = high->valuestring;
        if (cJSON_IsString(precip)) day.precip = precip->valuestring;
        info.daily.push_back(std::move(day));
    }
}
}  // namespace

WeatherInfo WeatherService::Fetch()
{
    WeatherInfo info;

    if (std::strlen(WEATHER_API_KEY) == 0) {
        info.text = "未配置天气 API Key";
        return info;
    }

    const std::string query = std::string("?key=") + WEATHER_API_KEY +
                              "&location=" + WEATHER_CITY + "&language=zh-Hans&unit=c";

    // 实况天气
    int status = 0;
    std::string body = HttpGet(std::string(kApiBase) + "now.json" + query, &status);
    if (status != 200 || body.empty()) {
        ESP_LOGW(TAG, "now.json bad response status=%d len=%u", status,
                 static_cast<unsigned>(body.size()));
        info.text = "天气服务不可用";
        return info;
    }

    cJSON* root = cJSON_Parse(body.c_str());
    if (root == nullptr) {
        info.text = "天气数据解析失败";
        return info;
    }

    cJSON* results = cJSON_GetObjectItem(root, "results");
    cJSON* first = cJSON_IsArray(results) ? cJSON_GetArrayItem(results, 0) : nullptr;
    cJSON* location = first ? cJSON_GetObjectItem(first, "location") : nullptr;
    cJSON* now = first ? cJSON_GetObjectItem(first, "now") : nullptr;
    cJSON* name = location ? cJSON_GetObjectItem(location, "name") : nullptr;
    cJSON* temperature = now ? cJSON_GetObjectItem(now, "temperature") : nullptr;
    cJSON* text = now ? cJSON_GetObjectItem(now, "text") : nullptr;

    if (cJSON_IsString(name)) info.city = name->valuestring;
    if (cJSON_IsString(temperature)) info.temperature = temperature->valuestring;
    if (cJSON_IsString(text)) info.text = text->valuestring;
    info.valid = !info.temperature.empty();
    cJSON_Delete(root);

    if (!info.valid) {
        info.text = "天气数据为空";
        return info;
    }

    // 三天预报
    int daily_status = 0;
    std::string daily_body = HttpGet(
        std::string(kApiBase) + "daily.json" + query + "&start=0&days=3", &daily_status);
    if (daily_status == 200 && !daily_body.empty()) {
        cJSON* daily_root = cJSON_Parse(daily_body.c_str());
        if (daily_root != nullptr) {
            cJSON* daily_results = cJSON_GetObjectItem(daily_root, "results");
            cJSON* daily_first =
                cJSON_IsArray(daily_results) ? cJSON_GetArrayItem(daily_results, 0) : nullptr;
            ParseDaily(daily_first, info);
            cJSON_Delete(daily_root);
        }
    } else {
        ESP_LOGW(TAG, "daily.json bad response status=%d", daily_status);
    }

    return info;
}
