#include "app_sdCard.h"

#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "drv_sdCard.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define SD_TEMP_NAME   "current.tmp"
#define SD_BACKUP_NAME "current.bak"
#define SD_TEMP_PATH   MOUNT_POINT "/" SD_TEMP_NAME
#define SD_BACKUP_PATH MOUNT_POINT "/" SD_BACKUP_NAME

static const char *TAG = "App_SD_Card";
static SemaphoreHandle_t s_write_mutex;
static FILE *s_file;
static char s_path[sizeof(MOUNT_POINT "/") + APP_SD_CARD_NAME_MAX];
static size_t s_written;
static bool s_write_failed;

struct App_SD_Card_File {
    FILE *fp;
};

esp_err_t App_SD_Card_Init(void)
{
    if (s_write_mutex != NULL) {
        return ESP_OK;
    }
    esp_err_t ret = Drv_SD_Card_Init();
    if (ret != ESP_OK) {
        return ret;
    }
    s_write_mutex = xSemaphoreCreateMutex();
    if (s_write_mutex == NULL) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "Mounted SD card at %s", MOUNT_POINT);
    return ESP_OK;
}

esp_err_t App_SD_Card_Get_Usage(uint64_t *out_total_bytes, uint64_t *out_free_bytes)
{
    if (s_write_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    return Drv_Get_SdCard_Usage(out_total_bytes, out_free_bytes);
}

static bool app_sd_card_valid_name(const char *name)
{
    if (name == NULL) {
        return false;
    }
    size_t len = strnlen(name, APP_SD_CARD_NAME_MAX + 1);
    if (len == 0 || len > APP_SD_CARD_NAME_MAX || name[0] == '.' || name[0] == ' ' ||
        name[len - 1] == '.' || name[len - 1] == ' ' ||
        strcasecmp(name, SD_TEMP_NAME) == 0 || strcasecmp(name, SD_BACKUP_NAME) == 0) {
        return false;
    }
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (c < 0x20 || c == 0x7f || strchr("/\\:*?\"<>|", c)) {
            return false;
        }
    }
    return true;
}

esp_err_t App_SD_Card_Write_Begin(const char *name)
{
    if (s_write_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!app_sd_card_valid_name(name)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (xSemaphoreTake(s_write_mutex, 0) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    snprintf(s_path, sizeof(s_path), "%s/%s", MOUNT_POINT, name);
    s_file = fopen(SD_TEMP_PATH, "wb");
    if (s_file == NULL) {
        ESP_LOGE(TAG, "Could not open upload temporary file: errno=%d", errno);
        xSemaphoreGive(s_write_mutex);
        return ESP_FAIL;
    }
    s_written = 0;
    s_write_failed = false;
    return ESP_OK;
}

static bool app_sd_card_owns_write(void)
{
    return s_write_mutex != NULL && xSemaphoreGetMutexHolder(s_write_mutex) == xTaskGetCurrentTaskHandle();
}

esp_err_t App_SD_Card_Write_Chunk(const void *data, size_t size)
{
    if (!app_sd_card_owns_write() || s_write_failed) {
        return ESP_ERR_INVALID_STATE;
    }
    if (data == NULL || size == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (fwrite(data, 1, size, s_file) != size) {
        s_write_failed = true;
        return ESP_FAIL;
    }
    s_written += size;
    return ESP_OK;
}

static bool app_sd_card_replace_file(void)
{
    struct stat info;
    bool replacing = stat(s_path, &info) == 0;
    if (replacing) {
        if (!S_ISREG(info.st_mode) || stat(SD_BACKUP_PATH, &info) == 0 || errno != ENOENT ||
            rename(s_path, SD_BACKUP_PATH) != 0) {
            return false;
        }
    } else if (errno != ENOENT) {
        return false;
    }

    if (rename(SD_TEMP_PATH, s_path) != 0) {
        if (replacing && rename(SD_BACKUP_PATH, s_path) != 0) {
            ESP_LOGE(TAG, "Could not restore previous file; check %s", SD_BACKUP_PATH);
        }
        return false;
    }
    if (replacing && remove(SD_BACKUP_PATH) != 0) {
        ESP_LOGW(TAG, "Could not remove backup: errno=%d", errno);
    }
    return true;
}

static void app_sd_card_remove_temp(void)
{
    if (remove(SD_TEMP_PATH) != 0 && errno != ENOENT) {
        ESP_LOGW(TAG, "Could not remove temporary file: errno=%d", errno);
    }
}

esp_err_t App_SD_Card_Write_Commit(void)
{
    if (!app_sd_card_owns_write()) {
        return ESP_ERR_INVALID_STATE;
    }
    bool closed = fclose(s_file) == 0;
    s_file = NULL;
    bool saved = closed && !s_write_failed && app_sd_card_replace_file();
    if (saved) {
        ESP_LOGI(TAG, "Saved %u bytes to %s", (unsigned)s_written, s_path);
    } else {
        ESP_LOGE(TAG, "Could not commit %s: errno=%d", s_path, errno);
        app_sd_card_remove_temp();
    }
    xSemaphoreGive(s_write_mutex);
    return saved ? ESP_OK : ESP_FAIL;
}

void App_SD_Card_Write_Abort(void)
{
    if (app_sd_card_owns_write()) {
        fclose(s_file);
        s_file = NULL;
        app_sd_card_remove_temp();
        xSemaphoreGive(s_write_mutex);
    }
}

esp_err_t App_SD_Card_Read_Open(const char *name, App_SD_Card_File_t *out_file)
{
    if (out_file == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out_file = NULL;
    if (s_write_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!app_sd_card_valid_name(name)) {
        return ESP_ERR_INVALID_ARG;
    }

    char path[sizeof(MOUNT_POINT "/") + APP_SD_CARD_NAME_MAX];
    snprintf(path, sizeof(path), "%s/%s", MOUNT_POINT, name);

    FILE *fp = fopen(path, "rb");
    if (fp == NULL) {
        ESP_LOGW(TAG, "Could not open %s: errno=%d", path, errno);
        return (errno == ENOENT) ? ESP_ERR_NOT_FOUND : ESP_FAIL;
    }

    App_SD_Card_File_t file = calloc(1, sizeof(*file));
    if (file == NULL) {
        fclose(fp);
        return ESP_ERR_NO_MEM;
    }
    file->fp = fp;
    *out_file = file;
    return ESP_OK;
}

esp_err_t App_SD_Card_Read_Chunk(App_SD_Card_File_t file, void *buf, size_t size, size_t *bytes_read)
{
    if (file == NULL || file->fp == NULL || buf == NULL || size == 0 || bytes_read == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    *bytes_read = fread(buf, 1, size, file->fp);
    if (*bytes_read < size && ferror(file->fp)) {
        ESP_LOGE(TAG, "Read failed: errno=%d", errno);
        return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t App_SD_Card_Read_Seek(App_SD_Card_File_t file, size_t offset)
{
    if (file == NULL || file->fp == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (offset > LONG_MAX) {
        return ESP_ERR_INVALID_ARG;
    }
    if (fseek(file->fp, (long)offset, SEEK_SET) != 0) {
        ESP_LOGE(TAG, "Seek to %u failed: errno=%d", (unsigned)offset, errno);
        return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t App_SD_Card_Read_Close(App_SD_Card_File_t *file)
{
    if (file == NULL || *file == NULL) {
        return ESP_OK;
    }

    int ret = fclose((*file)->fp);
    free(*file);
    *file = NULL;
    if (ret != 0) {
        ESP_LOGE(TAG, "Close failed: errno=%d", errno);
        return ESP_FAIL;
    }
    return ESP_OK;
}