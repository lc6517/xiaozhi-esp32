#ifndef LC_SD_CARD_H
#define LC_SD_CARD_H

class SdCard {
public:
    // 挂载 SD 卡到 SD_MOUNT_POINT，重复调用安全
    static bool Mount();
    static bool mounted() { return mounted_; }

private:
    static bool mounted_;
};

#endif  // LC_SD_CARD_H
