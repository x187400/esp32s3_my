#ifndef APP_SDCARD_H
#define APP_SDCARD_H

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#define APP_SD_CARD_NAME_MAX 120  // UTF-8 字节数

typedef struct App_SD_Card_File *App_SD_Card_File_t;

/* 开机调用一次，要求 SPI 总线已初始化。 */
esp_err_t App_SD_Card_Init(void);

/* 查询 SD 卡总容量和剩余容量，单位为字节。 */
esp_err_t App_SD_Card_Get_Usage(uint64_t *out_total_bytes, uint64_t *out_free_bytes);

/* 以只读方式打开 SD 卡根目录下的文件；成功后需调用 Read_Close 释放。 */
esp_err_t App_SD_Card_Read_Open(const char *name, App_SD_Card_File_t *out_file);

/* 读取最多 size 字节。到达文件末尾时返回 ESP_OK，并通过 bytes_read 告知实际字节数。 */
esp_err_t App_SD_Card_Read_Chunk(App_SD_Card_File_t file, void *buf, size_t size, size_t *bytes_read);

/* 从文件开头跳转到指定字节偏移。 */
esp_err_t App_SD_Card_Read_Seek(App_SD_Card_File_t file, size_t offset);

/* 关闭文件并释放句柄，同时把调用方的句柄置为 NULL。 */
esp_err_t App_SD_Card_Read_Close(App_SD_Card_File_t *file);

/* 传入不含目录的文件名。同一任务完成 Begin → Chunk → Commit / Abort。
 * Begin 成功后必须 Commit 或 Abort；Commit 无论成功与否都结束本次写入。
 * 未挂载返回 ESP_ERR_INVALID_STATE，正在写入返回 ESP_ERR_TIMEOUT。
 */
esp_err_t App_SD_Card_Write_Begin(const char *name);
esp_err_t App_SD_Card_Write_Chunk(const void *data, size_t size);
esp_err_t App_SD_Card_Write_Commit(void);
void App_SD_Card_Write_Abort(void);

#endif