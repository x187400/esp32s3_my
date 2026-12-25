#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "drv_es8311.h"
#include "Rtos_Task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "app_es8311.h"
#include "esp_log.h"

static const char *TAG = "App_ES8311";

/* 当前 SD 卡只有一首歌曲，后续再由播放命令传入实际文件名。 */
#define AUDIO_DEFAULT_FILE_NAME "陈奕迅 - 陀飞轮.wav"

typedef struct {
    uint16_t audio_format;
    uint16_t channels;
    uint32_t sample_rate;
    uint32_t byte_rate;
    uint16_t block_align;
    uint16_t bits_per_sample;
    uint32_t data_offset;
    uint32_t data_size;
} Wav_Info_t;

static TaskHandle_t audio_task = NULL;
static QueueHandle_t audio_cmd_queue = NULL;
static SemaphoreHandle_t audio_player_lock = NULL;
static SemaphoreHandle_t audio_status_lock = NULL;
static Audio_State_t s_play_state = AUDIO_STATE_IDLE;
static char s_current_song[APP_SD_CARD_NAME_MAX + 1];

typedef struct {
    Audio_Cmd_t cmd;
    char filename[APP_SD_CARD_NAME_MAX + 1];
} Audio_Msg_t;

#define AUDIO_PLAY_CHUNK_SIZE 4096
static uint8_t s_pcm_buf[AUDIO_PLAY_CHUNK_SIZE];

static void app_audio_pause(void);
static bool app_audio_resume(void);

static void app_audio_status_set(Audio_State_t state, const char *song)
{
    if (audio_status_lock != NULL) {
        xSemaphoreTake(audio_status_lock, portMAX_DELAY);
    }
    s_play_state = state;
    if (song != NULL) {
        snprintf(s_current_song, sizeof(s_current_song), "%s", song);
    }
    if (audio_status_lock != NULL) {
        xSemaphoreGive(audio_status_lock);
    }
}

static uint16_t wav_le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t wav_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static esp_err_t wav_read_exact(App_SD_Card_File_t file, void *buf, size_t len)
{
    uint8_t *p = (uint8_t *)buf;
    size_t total = 0;

    while (total < len) {
        size_t got = 0;
        esp_err_t ret = App_SD_Card_Read_Chunk(file, p + total, len - total, &got);
        if (ret != ESP_OK) {
            return ret;
        }
        if (got == 0) {
            return ESP_FAIL;
        }
        total += got;
    }
    return ESP_OK;
}

/**
 * @brief 解析 WAV 的 RIFF / fmt / data 块
 * @note 解析成功后文件位置位于 data 块开头
 */
static esp_err_t app_wav_parse(App_SD_Card_File_t file, Wav_Info_t *info)
{
    uint8_t riff[12];
    if (file == NULL || info == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t ret = wav_read_exact(file, riff, sizeof(riff));
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Read RIFF header failed");
        return ret;
    }
    if (memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0) {
        ESP_LOGE(TAG, "Not a RIFF/WAVE file");
        return ESP_ERR_INVALID_RESPONSE;
    }

    memset(info, 0, sizeof(*info));
    bool fmt_found = false;
    bool data_found = false;
    size_t offset = 12;

    while (!(fmt_found && data_found)) {
        uint8_t chunk[8];
        ret = wav_read_exact(file, chunk, sizeof(chunk));
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Read WAV chunk header failed");
            return ret;
        }
        offset += sizeof(chunk);
        uint32_t chunk_size = wav_le32(chunk + 4);
        bool is_fmt = !fmt_found && memcmp(chunk, "fmt ", 4) == 0;
        bool is_data = !data_found && memcmp(chunk, "data", 4) == 0;

        if (is_fmt) {
            if (chunk_size < 16) {
                ESP_LOGE(TAG, "Invalid fmt chunk size: %u", (unsigned)chunk_size);
                return ESP_ERR_INVALID_SIZE;
            }
            uint8_t fmt[16];
            ret = wav_read_exact(file, fmt, sizeof(fmt));
            if (ret != ESP_OK) {
                ESP_LOGE(TAG, "Read fmt chunk failed");
                return ret;
            }
            info->audio_format = wav_le16(fmt);
            info->channels = wav_le16(fmt + 2);
            info->sample_rate = wav_le32(fmt + 4);
            info->byte_rate = wav_le32(fmt + 8);
            info->block_align = wav_le16(fmt + 12);
            info->bits_per_sample = wav_le16(fmt + 14);
            fmt_found = true;
            offset += sizeof(fmt);
            uint64_t next = (uint64_t)offset + (uint64_t)(chunk_size - sizeof(fmt)) +
                            (chunk_size & 1U);
            if (next > SIZE_MAX) {
                return ESP_ERR_INVALID_SIZE;
            }
            offset = (size_t)next;
        } else if (is_data) {
            if (offset > UINT32_MAX) {
                return ESP_ERR_INVALID_SIZE;
            }
            info->data_offset = (uint32_t)offset;
            info->data_size = chunk_size;
            data_found = true;
            uint64_t next = (uint64_t)offset + (uint64_t)chunk_size + (chunk_size & 1U);
            if (next > SIZE_MAX) {
                return ESP_ERR_INVALID_SIZE;
            }
            offset = (size_t)next;
        } else {
            uint64_t next = (uint64_t)offset + (uint64_t)chunk_size + (chunk_size & 1U);
            if (next > SIZE_MAX) {
                return ESP_ERR_INVALID_SIZE;
            }
            offset = (size_t)next;
        }

        if (!(fmt_found && data_found)) {
            ret = App_SD_Card_Read_Seek(file, offset);
            if (ret != ESP_OK) {
                ESP_LOGE(TAG, "Seek to WAV chunk failed");
                return ret;
            }
        }
    }

    if (info->audio_format != 1 || info->bits_per_sample != 16 ||
        (info->channels != 1 && info->channels != 2) || info->sample_rate == 0 ||
        info->block_align != info->channels * 2) {
        ESP_LOGE(TAG, "Unsupported WAV format: fmt=%u ch=%u rate=%u bits=%u align=%u",
                 (unsigned)info->audio_format, (unsigned)info->channels,
                 (unsigned)info->sample_rate, (unsigned)info->bits_per_sample,
                 (unsigned)info->block_align);
        return ESP_ERR_NOT_SUPPORTED;
    }

    ret = App_SD_Card_Read_Seek(file, info->data_offset);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Seek to PCM data failed");
        return ret;
    }
    return ESP_OK;
}

static void app_audio_play(const char *filename)
{
    App_SD_Card_File_t file = NULL;
    Wav_Info_t info;

    ESP_LOGI(TAG, "Play request: %s", filename);
    app_audio_status_set(AUDIO_STATE_PLAYING, filename);
    esp_err_t ret = App_SD_Card_Read_Open(filename, &file);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Open WAV failed: %s", esp_err_to_name(ret));
        app_audio_status_set(AUDIO_STATE_ERROR, NULL);
        return;
    }

    ret = app_wav_parse(file, &info);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Parse WAV failed: %s", esp_err_to_name(ret));
        App_SD_Card_Read_Close(&file);
        app_audio_status_set(AUDIO_STATE_ERROR, NULL);
        return;
    }

    ESP_LOGI(TAG, "WAV parsed: %u Hz, %u ch, %u bit, block=%u, data=%u bytes @%u",
             (unsigned)info.sample_rate, (unsigned)info.channels,
             (unsigned)info.bits_per_sample, (unsigned)info.block_align,
             (unsigned)info.data_size, (unsigned)info.data_offset);

    bool stream_started = false;
    ret = Drv_ES8311_StreamStart(ES8311_MODE_DAC, info.sample_rate, info.channels);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Start audio stream failed: %s", esp_err_to_name(ret));
    } else {
        stream_started = true;
        Drv_Es8311_PA_Enable(true);
        ret = Drv_ES8311_Mute(false);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Unmute failed: %s", esp_err_to_name(ret));
        }
    }

    if (stream_started && ret == ESP_OK) {
        size_t remaining = info.data_size;
        bool paused = false;
        bool stopped = false;

        while (remaining > 0 && !stopped) {
            Audio_Msg_t cmd_msg;

            /* 暂停时阻塞等命令；播放中非阻塞检查，避免影响供数。 */
            BaseType_t got_cmd = paused
                ? xQueueReceive(audio_cmd_queue, &cmd_msg, portMAX_DELAY)
                : xQueueReceive(audio_cmd_queue, &cmd_msg, 0);
            if (got_cmd == pdTRUE) {
                if (cmd_msg.cmd == AUDIO_CMD_STOP || cmd_msg.cmd == AUDIO_CMD_EXIT) {
                    ESP_LOGI(TAG, "Playback stopped by command");
                    stopped = true;
                    break;
                }
                if (cmd_msg.cmd == AUDIO_CMD_PAUSE && !paused) {
                    app_audio_pause();
                    paused = true;
                } else if (cmd_msg.cmd == AUDIO_CMD_PLAY && paused) {
                    if (!app_audio_resume()) {
                        ret = ESP_FAIL;
                        break;
                    }
                    paused = false;
                }
                continue;
            }
            if (paused) {
                continue;
            }

            size_t to_read = remaining > AUDIO_PLAY_CHUNK_SIZE
                                 ? AUDIO_PLAY_CHUNK_SIZE : remaining;
            to_read -= to_read % info.block_align;
            if (to_read == 0) {
                break;
            }

            size_t got = 0;
            ret = App_SD_Card_Read_Chunk(file, s_pcm_buf, to_read, &got);
            if (ret != ESP_OK) {
                ESP_LOGE(TAG, "Read PCM failed: %s", esp_err_to_name(ret));
                break;
            }
            if (got == 0) {
                break;
            }

            got -= got % info.block_align;
            if (got == 0) {
                break;
            }

            ret = Drv_ES8311_Write(s_pcm_buf, got);
            if (ret != ESP_OK) {
                ESP_LOGE(TAG, "Write PCM failed: %s", esp_err_to_name(ret));
                break;
            }
            remaining -= got;
        }

        if (remaining == 0) {
            /* 等待 DMA 中最后的数据输出完成 */
            vTaskDelay(pdMS_TO_TICKS(30));
        }
    }

    if (stream_started) {
        Drv_ES8311_Mute(true);
        Drv_Es8311_PA_Enable(false);
        Drv_ES8311_StreamStop(ES8311_MODE_DAC);
    }
    App_SD_Card_Read_Close(&file);
    app_audio_status_set((stream_started && ret == ESP_OK)
                             ? AUDIO_STATE_IDLE : AUDIO_STATE_ERROR,
                         NULL);
}

static void app_audio_pause(void)
{
    Drv_ES8311_Mute(true);
    Drv_Es8311_PA_Enable(false);
    app_audio_status_set(AUDIO_STATE_PAUSED, NULL);
    ESP_LOGI(TAG, "Playback paused");
}

static bool app_audio_resume(void)
{
    Drv_Es8311_PA_Enable(true);
    if (Drv_ES8311_Mute(false) != ESP_OK) {
        ESP_LOGE(TAG, "Resume unmute failed");
        return false;
    }
    app_audio_status_set(AUDIO_STATE_PLAYING, NULL);
    ESP_LOGI(TAG, "Playback resumed");
    return true;
}

static void app_audio_task(void *pvParameters)
{
    (void)pvParameters;
    Audio_Msg_t msg;

    for (;;) {
        if (xQueueReceive(audio_cmd_queue, &msg, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        switch (msg.cmd) {
        case AUDIO_CMD_PLAY:
            app_audio_play(msg.filename);
            break;
        case AUDIO_CMD_PAUSE:
            // TODO: 暂停播放
            break;
        case AUDIO_CMD_STOP:
            // TODO: 停止播放并关闭功放
            break;
        case AUDIO_CMD_EXIT:
            // TODO: 退出播放任务, 删除任务和命令队列
            break;
        default:
            break;
        }
    }
}

void App_Es8311_Init(void)
{
    Drv_Es8311_Init();
    if (audio_player_lock == NULL) {
        audio_player_lock = xSemaphoreCreateMutex();
    }
    if (audio_status_lock == NULL) {
        audio_status_lock = xSemaphoreCreateMutex();
    }
}

esp_err_t App_Es8311_PlayerOpen(void)
{
    /* 1. 检查播放器锁是否创建 */
    if (audio_player_lock == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    /* 2. 尝试获取播放器锁 */
    if (xSemaphoreTake(audio_player_lock, portMAX_DELAY) != pdTRUE) {
        return ESP_FAIL;
    }

    /* 3. 如果播放任务已存在，直接返回 */
    if (audio_task != NULL) {
        xSemaphoreGive(audio_player_lock);
        return ESP_OK;
    }

    /* 4. 创建命令队列 */
    if (audio_cmd_queue == NULL) {
        audio_cmd_queue = xQueueCreate(8, sizeof(Audio_Msg_t));
        if (audio_cmd_queue == NULL) {
            xSemaphoreGive(audio_player_lock);
            return ESP_ERR_NO_MEM;
        }
    }

    /* 5. 创建播放任务 */
    Rtos_Task_Create(app_audio_task, "app_audio_task",
                     RTOS_TASK_STACK_MID, NULL,
                     RTOS_TASK_PRIO_MID, &audio_task);
    if (audio_task == NULL) {
        vQueueDelete(audio_cmd_queue);
        audio_cmd_queue = NULL;
        xSemaphoreGive(audio_player_lock);
        return ESP_FAIL;
    }

    xSemaphoreGive(audio_player_lock);
    return ESP_OK;
}

static void app_audio_send_cmd(Audio_Cmd_t cmd)
{
    if (audio_cmd_queue == NULL) {
        return;
    }

    Audio_Msg_t msg = {
        .cmd = cmd,
    };
    if (cmd == AUDIO_CMD_PLAY) {
        snprintf(msg.filename, sizeof(msg.filename), "%s", AUDIO_DEFAULT_FILE_NAME);
    }
    xQueueSend(audio_cmd_queue, &msg, 0);
}

void App_Es8311_Play_Action(Audio_Cmd_t cmd)
{
    if (audio_task == NULL) {
        return;
    }
    app_audio_send_cmd(cmd);
}

void App_Es8311_Get_Status(App_Es8311_Status_t *status)
{
    if (status == NULL) {
        return;
    }
    memset(status, 0, sizeof(*status));

    if (audio_status_lock != NULL) {
        xSemaphoreTake(audio_status_lock, portMAX_DELAY);
    }
    status->state = s_play_state;
    snprintf(status->song, sizeof(status->song), "%s", s_current_song);
    if (audio_status_lock != NULL) {
        xSemaphoreGive(audio_status_lock);
    }

    status->volume = Drv_Es8311_Get_Volume();
    status->muted = Drv_ES8311_Is_Muted();
}