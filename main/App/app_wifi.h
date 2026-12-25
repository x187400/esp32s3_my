#ifndef APP_WIFI_H
#define APP_WIFI_H

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#define WIFI_SSID       "SY_Guest"
#define WIFI_PASSWORD   "chenyi@123"

typedef struct {
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
    uint8_t weekday;   // 0=星期日，1=星期一 ... 6=星期六
} App_Time_t;

/* 时间更新标志枚举*/
typedef enum{
    YEAR = 0x01,
    MONTH = 0x02,
    DAY = 0x04,
    HOUR = 0x08,
    MINUTE = 0x10,
    SECOND = 0x20,
    WEEKDAY = 0x40
}App_Time_Update_Flag_t;

typedef void (*App_Time_Update_Callback_t)(const App_Time_t *now);

typedef struct{
    App_Time_Update_Flag_t flag;
    App_Time_Update_Callback_t cb;
}App_Time_Update_t;


/* 启动异步联网；返回 ESP_OK 不代表已经获得 IP。仅初始化一次。 */
esp_err_t App_Wifi_Init(void);

/* 查询 SNTP 是否已成功同步。 */
bool App_Wifi_Is_Time_Synced(void);

/**
 * @brief 获取格式化后的本地时间，例如 "2026-12-23 16:30:00"
 * @param out 输出时间结构体指针
 * @return ESP_OK 成功，其他失败（例如时间未同步或参数无效）
 */
esp_err_t App_Wifi_Get_Time_Str(App_Time_t *out);

/**
 * @brief 注册时间更新回调函数
 * @param flag 时间更新标志，指定哪些时间字段发生变化时触发回调
 * @param cb 回调函数指针
 * @return ESP_OK 成功，其他失败（例如无可用回调槽）
 */
esp_err_t App_Time_Update_Callback_Register(App_Time_Update_Flag_t flag, App_Time_Update_Callback_t cb);

#endif