#ifndef __STA_MFG_H__
#define __STA_MFG_H__

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

typedef void (*Mfg_Cmd_Handler_t)(int argc, char **argv);

typedef struct {
    const char        *cmd;      // 主命令，如 "wifi"
    const char        *sub;      // 子命令，如 "set"；NULL 表示无子命令
    const char        *help;     // help 中显示的说明
    Mfg_Cmd_Handler_t  handler;  // 命令处理函数
} Mfg_Cmd_Str;

void Sta_Mfg_Init(void);
esp_err_t Sta_Mfg_Execute(const char *line);

#endif /* __STA_MFG_H__ */
