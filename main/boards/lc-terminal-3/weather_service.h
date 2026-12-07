#ifndef LC_WEATHER_SERVICE_H
#define LC_WEATHER_SERVICE_H

#include <string>
#include <vector>

// 单日预报（心知天气 daily.json）
struct DailyWeather {
    std::string text_day;
    std::string low;
    std::string high;
    std::string precip;
};

struct WeatherInfo {
    bool valid = false;
    std::string city;
    std::string temperature;
    std::string text;
    std::vector<DailyWeather> daily;  // 未来 3 天
};

class WeatherService {
public:
    WeatherInfo Fetch();
};

#endif  // LC_WEATHER_SERVICE_H
