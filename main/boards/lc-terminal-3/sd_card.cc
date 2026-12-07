#include "sd_card.h"

#include <driver/sdspi_host.h>
#include <driver/spi_master.h>
#include <esp_log.h>
#include <esp_vfs_fat.h>
#include <sdmmc_cmd.h>

#include "config.h"

#define TAG "LcSdCard"

bool SdCard::mounted_ = false;

bool SdCard::Mount() {
    if (mounted_) {
        return true;
    }

    spi_bus_config_t bus_config = {};
    bus_config.mosi_io_num = SD_MOSI_PIN;
    bus_config.miso_io_num = SD_MISO_PIN;
    bus_config.sclk_io_num = SD_SCK_PIN;
    bus_config.quadwp_io_num = -1;
    bus_config.quadhd_io_num = -1;
    bus_config.max_transfer_sz = 4096;

    esp_err_t err = spi_bus_initialize(SPI3_HOST, &bus_config, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SPI3 初始化失败: %s", esp_err_to_name(err));
        return false;
    }

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI3_HOST;

    sdspi_device_config_t slot_config = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_config.host_id = SPI3_HOST;
    slot_config.gpio_cs = SD_CS_PIN;

    esp_vfs_fat_sdmmc_mount_config_t mount_config = {};
    mount_config.format_if_mount_failed = false;
    mount_config.max_files = 8;
    mount_config.allocation_unit_size = 16 * 1024;

    sdmmc_card_t* card = nullptr;
    err = esp_vfs_fat_sdspi_mount(SD_MOUNT_POINT, &host, &slot_config, &mount_config, &card);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SD 卡挂载失败: %s", esp_err_to_name(err));
        return false;
    }

    mounted_ = true;
    ESP_LOGI(TAG, "SD 卡已挂载到 %s", SD_MOUNT_POINT);
    return true;
}
