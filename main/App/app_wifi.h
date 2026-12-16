#ifndef APP_WIFI_H
#define APP_WIFI_H

#include "esp_err.h"

#define WIFI_SSID       "SY_Guest"
#define WIFI_PASSWORD   "chenyi@123"

/* 启动异步联网；返回 ESP_OK 不代表已经获得 IP。仅初始化一次。 */
esp_err_t App_Wifi_Init(void);

#endif