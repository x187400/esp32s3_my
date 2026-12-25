#include <stdbool.h>
#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "sdmmc_cmd.h"
#include "driver/sdmmc_host.h"
#include "esp_vfs_fat.h"
#include "proj_cfg.h"
#include "drv_sdCard.h"
#include <stddef.h>

static const char *TAG = "Drv_SdCard";
static sdmmc_card_t *s_card;

esp_err_t Drv_SD_Card_Init(void)
{
    esp_err_t ret = ESP_OK;
    const char mount_point[] = MOUNT_POINT;

    if (s_card != NULL) {
        return ESP_OK;
    }

    esp_vfs_fat_sdmmc_mount_config_t mount_config = {
        .format_if_mount_failed = false,
        .max_files = 5,
        .allocation_unit_size = 16 * 1024,
    };

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI2_HOST;  // 使用 Board 已初始化的总线，SDSPI mount 管理片选设备
    /* 默认 20MHz 在部分杜邦线/SD 卡上容易读超时，先降到 10MHz 提高稳定性 */
    host.max_freq_khz = 10000;
    sdspi_device_config_t dev_cfg = {
        .host_id = host.slot,
        .gpio_cs = SPI_TF_CS_PIN,
        .gpio_cd = SDSPI_SLOT_NO_CD,
        .gpio_wp = SDSPI_SLOT_NO_WP,
        .gpio_int = SDSPI_SLOT_NO_INT,
    };
    ret = esp_vfs_fat_sdspi_mount(mount_point,&host,&dev_cfg,&mount_config,&s_card);
    if(ret != ESP_OK)
    {
        ESP_LOGE(TAG,"mount sys faild:%x,remove sdCard",ret);
        s_card = NULL;
        return ret;
    }
    return ret;
}

esp_err_t Drv_Get_SdCard_Usage(uint64_t *out_total_bytes, uint64_t *out_free_bytes)
{
    FATFS *fs = NULL;
    DWORD free_clusters = 0;

    if (s_card == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    FRESULT res = f_getfree("0:", &free_clusters, &fs);
    if (res != FR_OK || fs == NULL) {
        ESP_LOGE(TAG, "Get SD free space failed: %d", (int)res);
        return ESP_FAIL;
    }

    uint64_t cluster_bytes = (uint64_t)fs->csize * fs->ssize;
    uint64_t total_bytes = (uint64_t)(fs->n_fatent - 2) * cluster_bytes;
    uint64_t free_bytes = (uint64_t)free_clusters * cluster_bytes;

    if (out_total_bytes != NULL) {
        *out_total_bytes = total_bytes;
    }
    if (out_free_bytes != NULL) {
        *out_free_bytes = free_bytes;
    }
    return ESP_OK;
}