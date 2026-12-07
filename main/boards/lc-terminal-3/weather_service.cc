#include "weather_service.h"

#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_log.h>

#include <cJSON.h>

#include <cstring>

#include "config.h"

#define TAG "Weather"

namespace {
constexpr char kApiUrl[] = "https://api.seniverse.com/v3/weather/now.json";

std::string ReadResponse(esp_http_client_handle_t client)
{
    std::string body;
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
    return body;
}
}  // namespace

WeatherInfo WeatherService::Fetch()
{
    WeatherInfo info;

    if (std::strlen(WEATHER_API_KEY) == 0) {
        info.text = "未配置天气 API Key";
        return info;
    }

    std::string url = std::string(kApiUrl) + "?key=" + WEATHER_API_KEY +
                      "&location=" + WEATHER_CITY + "&language=zh-Hans&unit=c";

    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.timeout_ms = 15000;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.buffer_size = 2048;

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == nullptr) {
        info.text = "天气客户端初始化失败";
        return info;
    }

    esp_http_client_set_header(client, "Accept", "application/json");

    esp_err_t err = esp_http_client_open(client, 0);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "open failed: %s", esp_err_to_name(err));
        esp_http_client_cleanup(client);
        info.text = "天气请求失败";
        return info;
    }

    esp_http_client_fetch_headers(client);
    int status = esp_http_client_get_status_code(client);
    std::string body = ReadResponse(client);
    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    if (status != 200 || body.empty()) {
        ESP_LOGW(TAG, "bad response status=%d len=%u", status,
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

    if (!info.valid) {
        info.text = "天气数据为空";
    }

    cJSON_Delete(root);
    return info;
}
