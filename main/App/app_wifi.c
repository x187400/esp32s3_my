#include "app_wifi.h"
#include "app_web.h"
#include <time.h>
#include <stdlib.h>
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include <stdbool.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#include "nvs.h"

static const char *TAG = "App_Wifi";
static unsigned s_retry_count;
#define WIFI_MAX_RETRIES 5

/* 时间同步相关函数声明 */
static void app_time_sync_init(void);
static void app_time_timer_cb(void *arg);
static esp_err_t app_time_timer_init(void);
static void app_time_lock_init(void);
static void app_wifi_event_cb(void *arg, esp_event_base_t base,
                              int32_t id, void *data);
static bool sntp_started = false;
static volatile bool time_synced = false;

#define APP_TIME_CALLBACK_MAX 8
static App_Time_Update_t time_update[APP_TIME_CALLBACK_MAX];
static SemaphoreHandle_t s_time_lock = NULL;
static esp_timer_handle_t s_time_timer = NULL;
static App_Time_t s_last_time;
static bool s_last_time_valid = false;

/* 方式 B：只管理自己的两个字符串键，不访问驱动内部的 NVS 键。 */
static esp_err_t app_wifi_credentials_load(char *ssid, size_t ssid_capacity,
                                           char *password, size_t password_capacity)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open("wifi_cfg", NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return err;
    }

    err = nvs_get_str(handle, "ssid", ssid, &ssid_capacity);    
    if (err == ESP_OK) {
        err = nvs_get_str(handle, "password", password, &password_capacity);
    }
    nvs_close(handle);
    return err;
}

static esp_err_t app_wifi_credentials_save(const char *ssid, const char *password)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open("wifi_cfg", NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }

    err = nvs_set_str(handle, "ssid", ssid);
    if (err == ESP_OK) {
        err = nvs_set_str(handle, "password", password);
    }
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}

esp_err_t App_Wifi_Init(void)
{
    /* 设置时区为中国标准时间 */
    setenv("TZ", "CST-8", 1);
    tzset();

    esp_err_t timer_err = app_time_timer_init();
    if (timer_err != ESP_OK) {
        ESP_LOGE(TAG, "Time timer init failed: %s", esp_err_to_name(timer_err));
    }

    /* 不自动擦除 NVS，避免损失将来保存的业务数据。 */
    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS init: %s; back up data before erasing NVS",
                 esp_err_to_name(err));
        return err;
    }

    /* 字符串缓冲区比驱动数组多一个字节，用于末尾的 '\0'。 */
    char ssid[33] = {0};
    char password[65] = {0};
    err = app_wifi_credentials_load(ssid, sizeof(ssid),
                                    password, sizeof(password));
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        if (strlen(WIFI_SSID) == 0) {
            ESP_LOGW(TAG, "No saved credentials; set WIFI_SSID and WIFI_PASSWORD first");
            return ESP_OK;
        }
        if (strlen(WIFI_SSID) >= sizeof(ssid) ||
            strlen(WIFI_PASSWORD) >= sizeof(password)) {
            return ESP_ERR_INVALID_ARG;
        }

        /* 任一键缺失时完整重建两项，避免使用不完整的配置。 */
        memset(ssid, 0, sizeof(ssid));
        memset(password, 0, sizeof(password));
        memcpy(ssid, WIFI_SSID, strlen(WIFI_SSID));
        memcpy(password, WIFI_PASSWORD, strlen(WIFI_PASSWORD));
        err = app_wifi_credentials_save(ssid, password);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Save credentials: %s", esp_err_to_name(err));
            return err;
        }
        ESP_LOGI(TAG, "SSID and password saved to NVS namespace wifi_cfg");
    } else if (err != ESP_OK) 
    {
        /* 类型错误、容量错误等不自动覆盖或擦除。 */
        ESP_LOGE(TAG, "Read credentials: %s", esp_err_to_name(err));
        return err;
    } else {
        ESP_LOGI(TAG, "Using credentials from NVS namespace wifi_cfg");
    }

    if (ssid[0] == '\0') {
        ESP_LOGE(TAG, "Saved SSID is empty");
        return ESP_ERR_INVALID_ARG;
    }

    /* 本模块拥有网络基础设施，整个工程仅执行一次。 */
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_t *netif = esp_netif_create_default_wifi_sta();
    if (netif == NULL) {
        return ESP_ERR_NO_MEM;
    }

    wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init_cfg));
    ESP_ERROR_CHECK(esp_event_handler_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, app_wifi_event_cb, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, app_wifi_event_cb, NULL));

    /* 驱动仅使用 RAM；持久化由上面的 NVS 读写函数负责。 */
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));

    wifi_config_t config = {0};
    memcpy(config.sta.ssid, ssid, strlen(ssid));
    memcpy(config.sta.password, password, strlen(password));
    config.sta.threshold.authmode = password[0] == '\0'
        ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &config));

    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_LOGI(TAG, "Wi-Fi started; waiting for IP (2.4 GHz)");
    return ESP_OK;
}

/* ====================== 时间同步相关 ====================== */
static void app_time_lock_init(void)
{
    if (s_time_lock == NULL) {
        s_time_lock = xSemaphoreCreateMutex();
    }
}

static uint8_t app_time_update_reg(void)
{
    uint8_t index = APP_TIME_CALLBACK_MAX;
    for(int i = 0;i < APP_TIME_CALLBACK_MAX; i++)
    {
        if(time_update[i].cb == NULL)
        {
            index = i;
            break;
        }
    }

    return index;
}

static void app_time_timer_cb(void *arg)
{
    (void)arg;
    if (!time_synced) {
        return;
    }

    App_Time_t now;
    if (App_Wifi_Get_Time_Str(&now) != ESP_OK) {
        return;
    }

    App_Time_Update_Flag_t changed = 0;
    if (!s_last_time_valid) {
        changed = (App_Time_Update_Flag_t)(YEAR | MONTH | DAY | HOUR |
                                           MINUTE | SECOND | WEEKDAY);
        s_last_time_valid = true;
    } else {
        if (now.year != s_last_time.year) changed = (App_Time_Update_Flag_t)(changed | YEAR);
        if (now.month != s_last_time.month) changed = (App_Time_Update_Flag_t)(changed | MONTH);
        if (now.day != s_last_time.day) changed = (App_Time_Update_Flag_t)(changed | DAY);
        if (now.hour != s_last_time.hour) changed = (App_Time_Update_Flag_t)(changed | HOUR);
        if (now.minute != s_last_time.minute) changed = (App_Time_Update_Flag_t)(changed | MINUTE);
        if (now.second != s_last_time.second) changed = (App_Time_Update_Flag_t)(changed | SECOND);
        if (now.weekday != s_last_time.weekday) changed = (App_Time_Update_Flag_t)(changed | WEEKDAY);
    }
    s_last_time = now;

    if (changed == 0) {
        return;
    }

    App_Time_Update_t snapshot[APP_TIME_CALLBACK_MAX];
    int count = 0;
    if (s_time_lock != NULL) {
        xSemaphoreTake(s_time_lock, portMAX_DELAY);
    }
    for (int i = 0; i < APP_TIME_CALLBACK_MAX; i++) {
        if (time_update[i].cb != NULL) {
            snapshot[count++] = time_update[i];
        }
    }
    if (s_time_lock != NULL) {
        xSemaphoreGive(s_time_lock);
    }

    for (int i = 0; i < count; i++) {
        if ((snapshot[i].flag & changed) != 0) {
            snapshot[i].cb(&now);
        }
    }
}

static esp_err_t app_time_timer_init(void)
{
    if (s_time_timer != NULL) {
        return ESP_OK;
    }
    app_time_lock_init();
    if (s_time_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    const esp_timer_create_args_t args = {
        .callback = app_time_timer_cb,
        .arg = NULL,
        .name = "time_1s",
    };
    esp_err_t err = esp_timer_create(&args, &s_time_timer);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_timer_start_periodic(s_time_timer, 1000000ULL);
    if (err != ESP_OK) {
        esp_timer_delete(s_time_timer);
        s_time_timer = NULL;
    }
    return err;
}

static void app_time_sync_cb(struct timeval *tv)
{
    (void)tv;
    time_synced = true;
}

bool App_Wifi_Is_Time_Synced(void)
{
    return time_synced;
}

esp_err_t App_Time_Update_Callback_Register(App_Time_Update_Flag_t flag, App_Time_Update_Callback_t cb)
{
    if(cb == NULL || flag == 0){
        return ESP_ERR_INVALID_ARG;
    }
    app_time_lock_init();
    if (s_time_lock != NULL) {
        xSemaphoreTake(s_time_lock, portMAX_DELAY);
    }

    for (int i = 0; i < APP_TIME_CALLBACK_MAX; i++) {
        if (time_update[i].cb == cb && time_update[i].flag == flag) {
            if (s_time_lock != NULL) {
                xSemaphoreGive(s_time_lock);
            }
            return ESP_OK;
        }
    }

    uint8_t index = app_time_update_reg();
    if (index == APP_TIME_CALLBACK_MAX) {
        if (s_time_lock != NULL) {
            xSemaphoreGive(s_time_lock);
        }
        return ESP_ERR_NO_MEM;
    }
    time_update[index].flag = flag;
    time_update[index].cb = cb;
    if (s_time_lock != NULL) {
        xSemaphoreGive(s_time_lock);
    }
    return ESP_OK;
}

esp_err_t App_Wifi_Get_Time_Str(App_Time_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!time_synced) {
        return ESP_ERR_INVALID_STATE;
    }

    time_t now = time(NULL);
    struct tm local_time;
    if (localtime_r(&now, &local_time) == NULL) {
        return ESP_FAIL;
    }

    out->year = local_time.tm_year + 1900;
    out->month = local_time.tm_mon + 1;
    out->day = local_time.tm_mday;
    out->hour = local_time.tm_hour;
    out->minute = local_time.tm_min;
    out->second = local_time.tm_sec;
    out->weekday = local_time.tm_wday;

    return ESP_OK;
}

static void app_time_sync_init(void)
{
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("ntp.aliyun.com");
    cfg.sync_cb = app_time_sync_cb;
    esp_err_t err = esp_netif_sntp_init(&cfg);
    if (err == ESP_OK) {
        sntp_started = true;
        ESP_LOGI(TAG, "SNTP started");
    } else {
        ESP_LOGE(TAG, "SNTP init failed: %s", esp_err_to_name(err));
    }
}

/* 此回调在系统事件任务中运行，不在这里执行 OTA 或操作 LVGL。 */
static void app_wifi_event_cb(void *arg, esp_event_base_t base,
                              int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) 
    {
        esp_err_t err = esp_wifi_connect();
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "connect: %s", esp_err_to_name(err));
        }
    } 
    else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) 
    {
        const wifi_event_sta_disconnected_t *event = data;
        ESP_LOGW(TAG, "Disconnected, reason=%u", event->reason);
        App_Web_Stop();
        if (s_retry_count < WIFI_MAX_RETRIES) {
            ++s_retry_count;
            ESP_LOGI(TAG, "Retry %u/%u", s_retry_count, WIFI_MAX_RETRIES);
            esp_err_t err = esp_wifi_connect();
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "reconnect: %s", esp_err_to_name(err));
            }
        } else {
            ESP_LOGE(TAG, "Retries exhausted; check network/password and restart");
        }
    } 
    else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) 
    {
        const ip_event_got_ip_t *event = data;
        s_retry_count = 0;
        ESP_LOGI(TAG, "IP: " IPSTR, IP2STR(&event->ip_info.ip));
        esp_err_t err = App_Web_Start();
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "Open http://" IPSTR "/ in your browser",
                     IP2STR(&event->ip_info.ip));
        } else {
            ESP_LOGE(TAG, "Web server: %s", esp_err_to_name(err));
        }

        if (!sntp_started) {
            app_time_sync_init();
        }
    }
}