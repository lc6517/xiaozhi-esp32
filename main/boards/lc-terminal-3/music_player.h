#ifndef LC_MUSIC_PLAYER_H
#define LC_MUSIC_PLAYER_H

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

// 基于 SD 卡的音乐播放器：MP3/WAV 解码后直接写入 AudioService 的输出通道。
// 与语音链路互斥：一旦设备进入非 idle 状态，当前曲目自动停止。
class MusicPlayer {
public:
    static MusicPlayer& GetInstance();

    void Init();
    bool available() const { return initialized_ && !tracks_.empty(); }

    int TrackCount();
    std::string CurrentTitle();
    bool IsPlaying();
    bool IsPaused();

    void PlayIndex(int index);
    void Next();
    void Previous();
    void TogglePlayPause();
    void Stop();

    // 播放指定文件（闹钟铃声等一次性播放），文件存在时返回 true
    bool PlayFileIfExists(const std::string& path);

    void VolumeUp();
    void VolumeDown();
    void SetVolume(int volume);
    int Volume();

private:
    MusicPlayer() = default;
    void ScanPlaylist();
    void ScanDirectory(const char* dir, std::vector<std::string>& out);
    void TaskLoop();
    bool DecodeAndPlay(const std::string& path, bool one_shot);

    std::mutex mutex_;
    std::vector<std::string> tracks_;
    size_t index_ = 0;
    bool initialized_ = false;
    bool playing_ = false;
    bool paused_ = false;
    bool one_shot_ = false;
    bool stop_requested_ = false;
    bool next_requested_ = false;
    bool prev_requested_ = false;
    std::string request_path_;
    std::string current_title_;
    int volume_ = -1;
    TaskHandle_t task_ = nullptr;
};

#endif  // LC_MUSIC_PLAYER_H
