#ifndef APP_WEB_H
#define APP_WEB_H

#include "esp_err.h"

/* 由 Wi-Fi 事件任务串行调用，获得 IP 后启动，断线后停止。 */
esp_err_t App_Web_Start(void);
void App_Web_Stop(void);

#endif