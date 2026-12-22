#ifndef __APP_ES8311_H__
#define __APP_ES8311_H__

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "app_sdCard.h"

typedef enum {
    AUDIO_CMD_NONE = 0,
    AUDIO_CMD_PLAY,
    AUDIO_CMD_PAUSE,
    AUDIO_CMD_STOP,
    AUDIO_CMD_EXIT,
} Audio_Cmd_t;

typedef enum {
    AUDIO_STATE_IDLE = 0,
    AUDIO_STATE_PLAYING,
    AUDIO_STATE_PAUSED,
    AUDIO_STATE_ERROR,
} Audio_State_t;

typedef struct {
    Audio_State_t state;
    char song[APP_SD_CARD_NAME_MAX + 1];
    uint8_t volume;
    bool muted;
} App_Es8311_Status_t;

void App_Es8311_Init(void);

/* 打开播放器时调用：首次创建播放任务，重复调用不会创建新任务。 */
esp_err_t App_Es8311_PlayerOpen(void);
void App_Es8311_Play_Action(Audio_Cmd_t cmd);

/* 获取当前播放状态、歌曲名、音量和静音状态。 */
void App_Es8311_Get_Status(App_Es8311_Status_t *status);

#endif