#include "sta_mfg.h"
#include "proj_cfg.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

static const char *TAG = "STA_MFG";

#define MFG_LINE_MAX        128
#define MFG_MAX_ARGS        16

/* 最近一次执行的原始命令行（去掉尾部 \r\n） */
static char s_raw_line[MFG_LINE_MAX];

/* ========== 命令处理函数前置声明 ========== */

static void cmd_help(int argc, char **argv);
static void cmd_wifi_set(int argc, char **argv);

/* ========== 命令表 ========== */

static const Mfg_Cmd_Str s_cmd_table[] = {
    {
        "help",
        NULL,
        "help - list all commands",
        cmd_help,
    },
    {
        "wifi",
        "set",
        "wifi set <ssid> [password] - save WiFi to NVS (reboot to apply)",
        cmd_wifi_set,
    },
};

static const size_t s_cmd_count = sizeof(s_cmd_table) / sizeof(s_cmd_table[0]);

/* ========== 命令处理函数 ========== */

static void cmd_help(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    printf("\n===== MFG Console Commands =====\n");
    for (size_t i = 0; i < s_cmd_count; i++) {
        printf("  %s\n", s_cmd_table[i].help);
    }
    printf("================================\n\n");
}

/**
 * @brief 保存 WiFi 账号到 NVS，重启后生效
 *        格式: wifi set <ssid> [password]
 * @note  具体实现待后续补充
 */
static void cmd_wifi_set(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    
    printf("wifi set: TODO\n");
}

/* ========== 行解析与分派 ========== */

static int tokenize(char *line, char **argv, int max_argc)
{
    int argc = 0;
    char *p = line;

    while (*p != '\0' && argc < max_argc) {
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        argv[argc++] = p;
        while (*p != '\0' && *p != ' ' && *p != '\t') {
            p++;
        }
        if (*p != '\0') {
            *p++ = '\0';
        }
    }
    return argc;
}

esp_err_t Sta_Mfg_Execute(const char *line)
{
    if (line == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    char buf[MFG_LINE_MAX];
    size_t input_len = strnlen(line, sizeof(buf) - 1U);
    memcpy(buf, line, input_len);
    buf[input_len] = '\0';

    /* 去除尾部 \r\n */
    size_t len = strlen(buf);
    while (len > 0U && (buf[len - 1U] == '\n' || buf[len - 1U] == '\r')) {
        buf[--len] = '\0';
    }

    /* 可选目标前缀：ESP32 <cmd> 等价于 <cmd> */
    char *dispatch = buf;
    while (strncmp(dispatch, "ESP32", 5) == 0 &&
           (dispatch[5] == ' ' || dispatch[5] == '\t')) {
        char *p = dispatch + 5;
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (*p == '\0') {
            printf("Usage: ESP32 <command>\n");
            return ESP_OK;
        }
        dispatch = p;
    }
    if (strcmp(buf, "ESP32") == 0) {
        printf("Usage: ESP32 <command>\n");
        return ESP_OK;
    }
    if (dispatch != buf) {
        len = strlen(dispatch);
        memmove(buf, dispatch, len + 1U);
    }

    /* 保存去除尾部 \r\n 的原始行，供含空格参数解析使用 */
    memcpy(s_raw_line, buf, len + 1U);

    char *argv[MFG_MAX_ARGS] = {0};
    int argc = tokenize(buf, argv, MFG_MAX_ARGS);
    if (argc == 0) {
        return ESP_OK;
    }

    for (size_t i = 0; i < s_cmd_count; i++) {
        const Mfg_Cmd_Str *entry = &s_cmd_table[i];

        if (strcmp(argv[0], entry->cmd) != 0) {
            continue;
        }

        if (entry->sub == NULL) {
            entry->handler(argc, argv);
            return ESP_OK;
        }

        if (argc >= 2 && strcmp(argv[1], entry->sub) == 0) {
            entry->handler(argc, argv);
            return ESP_OK;
        }
    }

    ESP_LOGW(TAG, "Unknown command: '%s'", argv[0]);
    printf("Unknown command: %s\n", argv[0]);
    return ESP_ERR_NOT_FOUND;
}

/* ========== 控制台任务 ========== */

static void sta_mfg_task(void *arg)
{
    (void)arg;
    static char line[MFG_LINE_MAX];

    ESP_LOGI(TAG, "MFG console ready, type 'help' to list commands");

    while (1) {
        if (fgets(line, sizeof(line), stdin) != NULL) {
            size_t n = strlen(line);

            /* 行超长被截断：丢弃本行剩余字符 */
            if (n > 0U && line[n - 1U] != '\n') {
                int ch;
                while ((ch = getchar()) != EOF && ch != '\n') {
                    /* 丢弃 */
                }
                printf("command too long (max 127)\n");
                continue;
            }

            while (n > 0U && (line[n - 1U] == '\n' || line[n - 1U] == '\r')) {
                line[--n] = '\0';
            }
            if (n == 0U) {
                continue;
            }

            Sta_Mfg_Execute(line);
        } else {
            vTaskDelay(pdMS_TO_TICKS(50));
        }
    }
}

/* ========== 公开接口 ========== */

void Sta_Mfg_Init(void)
{
    /* stdin 设为无缓冲，适配 USB Serial/JTAG 控制台 */
    setvbuf(stdin, NULL, _IONBF, 0);

    BaseType_t ret = xTaskCreate(sta_mfg_task, "sta_mfg",
                                 4096, NULL, 4, NULL);
    if (ret != pdPASS) {
        ESP_LOGE(TAG, "Create sta_mfg task failed");
        return;
    }
    ESP_LOGI(TAG, "Sta_mfg initialized");
}
