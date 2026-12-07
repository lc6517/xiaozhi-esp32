#ifndef LC_WEATHER_SERVICE_H
#define LC_WEATHER_SERVICE_H

#include <string>

struct WeatherInfo {
    bool valid = false;
    std::string city;
    std::string temperature;
    std::string text;
};

class WeatherService {
public:
    WeatherInfo Fetch();
};

#endif  // LC_WEATHER_SERVICE_H
