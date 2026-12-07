#include "music_player.h"

#include <dirent.h>
#include <strings.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "application.h"
#include "audio_service.h"
#include "board.h"
#include "config.h"
#include "esp_ae_rate_cvt.h"
#include "esp_audio_dec_default.h"
#include "esp_audio_simple_dec.h"
#include "esp_audio_simple_dec_default.h"
#include "sd_card.h"

#define TAG "LcMusic"

namespace {

bool HasAudioSuffix(const char* name) {
    size_t len = std::strlen(name);
    if (len < 5) {
        return false;
    }
    const char* ext = name + len - 4;
    return strcasecmp(ext, ".mp3") == 0 || strcasecmp(ext, ".wav") == 0;
}

std::string BaseName(const std::string& path) {
    size_t pos = path.find_last_of('/');
    std::string name = (pos == std::string::npos) ? path : path.substr(pos + 1);
    size_t dot = name.find_last_of('.');
    if (dot != std::string::npos) {
        name.resize(dot);
    }
    return name;
}

esp_audio_simple_dec_type_t DecoderType(const std::string& path) {
    if (path.size() >= 4 && strcasecmp(path.c_str() + path.size() - 4, ".wav") == 0) {
        return ESP_AUDIO_SIMPLE_DEC_TYPE_WAV;
    }
    return ESP_AUDIO_SIMPLE_DEC_TYPE_MP3;
}

}  // namespace

MusicPlayer& MusicPlayer::GetInstance() {
    static MusicPlayer instance;
    return instance;
}

void MusicPlayer::ScanDirectory(const char* dir, std::vector<std::string>& out) {
    DIR* dp = opendir(dir);
    if (dp == nullptr) {
        return;
    }
    struct dirent* entry = nullptr;
    while ((entry = readdir(dp)) != nullptr) {
        if (entry->d_name[0] == '.' || !HasAudioSuffix(entry->d_name)) {
            continue;
        }
        out.push_back(std::string(dir) + "/" + entry->d_name);
    }
    closedir(dp);
}

void MusicPlayer::ScanPlaylist() {
    std::vector<std::string> found;
    ScanDirectory(SD_MUSIC_DIR, found);
    if (found.empty()) {
        ScanDirectory(SD_MOUNT_POINT, found);
    }
    std::sort(found.begin(), found.end());
    tracks_ = std::move(found);
    ESP_LOGI(TAG, "扫描到 %u 首曲目", static_cast<unsigned>(tracks_.size()));
}

void MusicPlayer::Init() {
    if (initialized_) {
        return;
    }

    // 注册内置解码器：MP3 走底层解码器注册，WAV 走简单解码器注册。
    static bool decoders_registered = false;
    if (!decoders_registered) {
        esp_audio_dec_register_default();
        esp_audio_simple_dec_register_default();
        decoders_registered = true;
    }

    if (!SdCard::mounted()) {
        ESP_LOGW(TAG, "SD 卡未挂载，音乐功能不可用");
        return;
    }
    ScanPlaylist();
    volume_ = Board::GetInstance().GetAudioCodec()->output_volume();
    xTaskCreate([](void* arg) {
        static_cast<MusicPlayer*>(arg)->TaskLoop();
    }, "music_player", 8192, this, 3, &task_);
    initialized_ = true;
}

int MusicPlayer::TrackCount() {
    std::lock_guard<std::mutex> lock(mutex_);
    return static_cast<int>(tracks_.size());
}

std::string MusicPlayer::CurrentTitle() {
    std::lock_guard<std::mutex> lock(mutex_);
    return current_title_;
}

bool MusicPlayer::IsPlaying() {
    std::lock_guard<std::mutex> lock(mutex_);
    return playing_;
}

bool MusicPlayer::IsPaused() {
    std::lock_guard<std::mutex> lock(mutex_);
    return paused_;
}

void MusicPlayer::PlayIndex(int index) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (tracks_.empty()) {
        return;
    }
    if (index < 0) {
        index = 0;
    }
    index_ = static_cast<size_t>(index) % tracks_.size();
    one_shot_ = false;
    request_path_.clear();
    playing_ = true;
    paused_ = false;
    stop_requested_ = false;
    current_title_ = BaseName(tracks_[index_]);
}

void MusicPlayer::Next() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (one_shot_ || tracks_.empty()) {
        return;
    }
    next_requested_ = true;
}

void MusicPlayer::Previous() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (one_shot_ || tracks_.empty()) {
        return;
    }
    prev_requested_ = true;
}

void MusicPlayer::TogglePlayPause() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (playing_) {
        paused_ = !paused_;
    } else if (!tracks_.empty()) {
        playing_ = true;
        paused_ = false;
        stop_requested_ = false;
        current_title_ = BaseName(tracks_[index_]);
    }
}

void MusicPlayer::Stop() {
    std::lock_guard<std::mutex> lock(mutex_);
    stop_requested_ = true;
    playing_ = false;
    paused_ = false;
    one_shot_ = false;
    current_title_.clear();
}

bool MusicPlayer::PlayFileIfExists(const std::string& path) {
    if (access(path.c_str(), R_OK) != 0) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    one_shot_ = true;
    request_path_ = path;
    playing_ = true;
    paused_ = false;
    stop_requested_ = false;
    current_title_ = BaseName(path);
    return true;
}

void MusicPlayer::VolumeUp() {
    int volume = Volume();
    if (volume < 100) {
        volume = std::min(100, volume + 10);
        Board::GetInstance().GetAudioCodec()->SetOutputVolume(volume);
        std::lock_guard<std::mutex> lock(mutex_);
        volume_ = volume;
    }
}

void MusicPlayer::VolumeDown() {
    int volume = Volume();
    if (volume > 0) {
        volume = std::max(0, volume - 10);
        Board::GetInstance().GetAudioCodec()->SetOutputVolume(volume);
        std::lock_guard<std::mutex> lock(mutex_);
        volume_ = volume;
    }
}

void MusicPlayer::SetVolume(int volume) {
    volume = std::clamp(volume, 0, 100);
    Board::GetInstance().GetAudioCodec()->SetOutputVolume(volume);
    std::lock_guard<std::mutex> lock(mutex_);
    volume_ = volume;
}

int MusicPlayer::Volume() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (volume_ < 0) {
        volume_ = Board::GetInstance().GetAudioCodec()->output_volume();
    }
    return volume_;
}

void MusicPlayer::TaskLoop() {
    while (true) {
        std::string path;
        bool one_shot = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stop_requested_) {
                stop_requested_ = false;
            }
            if (next_requested_) {
                next_requested_ = false;
                if (!one_shot_ && !tracks_.empty()) {
                    index_ = (index_ + 1) % tracks_.size();
                }
            }
            if (prev_requested_) {
                prev_requested_ = false;
                if (!one_shot_ && !tracks_.empty()) {
                    index_ = (index_ + tracks_.size() - 1) % tracks_.size();
                }
            }
            if (playing_ && !paused_) {
                if (one_shot_) {
                    path = request_path_;
                    one_shot = true;
                } else if (!tracks_.empty()) {
                    path = tracks_[index_];
                }
            }
        }

        if (path.empty()) {
            vTaskDelay(pdMS_TO_TICKS(60));
            continue;
        }

        bool finished = DecodeAndPlay(path, one_shot);

        std::lock_guard<std::mutex> lock(mutex_);
        if (stop_requested_) {
            stop_requested_ = false;
            playing_ = false;
            paused_ = false;
            one_shot_ = false;
        } else if (next_requested_ || prev_requested_) {
            // 由下一轮循环处理
        } else if (one_shot_) {
            one_shot_ = false;
            playing_ = false;
            current_title_.clear();
        } else if (finished) {
            if (!tracks_.empty()) {
                index_ = (index_ + 1) % tracks_.size();
                current_title_ = BaseName(tracks_[index_]);
            }
        } else {
            playing_ = false;
        }
    }
}

bool MusicPlayer::DecodeAndPlay(const std::string& path, bool request_one_shot) {
    FILE* fp = fopen(path.c_str(), "rb");
    if (fp == nullptr) {
        ESP_LOGE(TAG, "打开失败: %s", path.c_str());
        return false;
    }

    esp_audio_simple_dec_cfg_t dec_cfg = {};
    dec_cfg.dec_type = DecoderType(path);
    esp_audio_simple_dec_handle_t decoder = nullptr;
    if (esp_audio_simple_dec_open(&dec_cfg, &decoder) != ESP_AUDIO_ERR_OK) {
        ESP_LOGE(TAG, "解码器打开失败: %s", path.c_str());
        fclose(fp);
        return false;
    }

    std::vector<uint8_t> in_buf(4096);
    std::vector<uint8_t> out_buf(8192);
    esp_ae_rate_cvt_handle_t resampler = nullptr;
    int channels = 1;
    bool configured = false;
    bool finished = false;
    bool failed = false;

    while (!finished && !failed) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stop_requested_ || next_requested_ || prev_requested_ || !playing_ ||
                request_one_shot != one_shot_) {
                failed = true;
                break;
            }
        }
        if (Application::GetInstance().GetDeviceState() != kDeviceStateIdle) {
            // 语音链路占用音频输出时让出
            failed = true;
            break;
        }
        if (paused_) {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        size_t read_size = fread(in_buf.data(), 1, in_buf.size(), fp);
        bool eos = (read_size == 0);

        esp_audio_simple_dec_raw_t raw = {};
        raw.buffer = in_buf.data();
        raw.len = static_cast<uint32_t>(read_size);
        raw.eos = eos;

        while (true) {
            esp_audio_simple_dec_out_t out = {};
            out.buffer = out_buf.data();
            out.len = static_cast<uint32_t>(out_buf.size());

            auto ret = esp_audio_simple_dec_process(decoder, &raw, &out);
            if (ret == ESP_AUDIO_ERR_BUFF_NOT_ENOUGH) {
                out_buf.resize(out.needed_size);
                continue;
            }
            if (ret != ESP_AUDIO_ERR_OK) {
                ESP_LOGW(TAG, "解码失败: %d", ret);
                failed = true;
                break;
            }

            if (out.decoded_size > 0) {
                if (!configured) {
                    esp_audio_simple_dec_info_t info = {};
                    if (esp_audio_simple_dec_get_info(decoder, &info) == ESP_AUDIO_ERR_OK) {
                        channels = info.channel > 0 ? info.channel : 1;
                        if (info.sample_rate > 0 &&
                            info.sample_rate != AUDIO_OUTPUT_SAMPLE_RATE) {
                            esp_ae_rate_cvt_cfg_t cfg = {};
                            cfg.src_rate = info.sample_rate;
                            cfg.dest_rate = AUDIO_OUTPUT_SAMPLE_RATE;
                            cfg.channel = 1;
                            cfg.bits_per_sample = ESP_AUDIO_BIT16;
                            cfg.complexity = 2;
                            cfg.perf_type = ESP_AE_RATE_CVT_PERF_TYPE_SPEED;
                            if (esp_ae_rate_cvt_open(&cfg, &resampler) != ESP_AE_ERR_OK) {
                                resampler = nullptr;
                            }
                        }
                    }
                    configured = true;
                }

                size_t samples = out.decoded_size / sizeof(int16_t);
                const int16_t* pcm = reinterpret_cast<const int16_t*>(out_buf.data());
                std::vector<int16_t> mono;
                if (channels >= 2) {
                    mono.resize(samples / 2);
                    for (size_t i = 0; i < mono.size(); ++i) {
                        mono[i] = static_cast<int16_t>((pcm[i * 2] + pcm[i * 2 + 1]) / 2);
                    }
                } else {
                    mono.assign(pcm, pcm + samples);
                }

                std::vector<int16_t> output;
                if (resampler != nullptr) {
                    uint32_t capacity = 0;
                    esp_ae_rate_cvt_get_max_out_sample_num(resampler, mono.size(), &capacity);
                    output.resize(capacity);
                    uint32_t actual = capacity;
                    esp_ae_rate_cvt_process(resampler, (esp_ae_sample_t)mono.data(),
                                            static_cast<uint32_t>(mono.size()),
                                            (esp_ae_sample_t)output.data(), &actual);
                    output.resize(actual);
                } else {
                    output = std::move(mono);
                }

                Application::GetInstance().GetAudioService().WriteExternalPcm(output);
            }

            if (raw.consumed == 0) {
                break;
            }
            raw.buffer += raw.consumed;
            raw.len -= raw.consumed;
            raw.consumed = 0;
            if (raw.len == 0) {
                break;
            }
        }

        if (eos) {
            finished = true;
        }
    }

    if (resampler != nullptr) {
        esp_ae_rate_cvt_close(resampler);
    }
    esp_audio_simple_dec_close(decoder);
    fclose(fp);
    return !failed;
}
