#include "app_web.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "app_sdCard.h"
#include "app_es8311.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"

static const char *TAG = "App_Web";
static httpd_handle_t s_server;

#define AUDIO_MAX_SIZE   (64U * 1024U * 1024U)
#define AUDIO_BLOCK_SIZE 4096

/* HTML 编译进固件，不依赖 SPIFFS，也无需连接外部 CDN。 */
extern const char wifi_index_start[] asm("_binary_wifi_index_html_start");

static esp_err_t app_web_index_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, wifi_index_start);
}

static esp_err_t app_web_status_get(httpd_req_t *req)
{
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t info = {0};
    if (netif == NULL || esp_netif_get_ip_info(netif, &info) != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "Network unavailable");
    }

    wifi_ap_record_t ap = {0};
    bool wifi_connected = (esp_wifi_sta_get_ap_info(&ap) == ESP_OK);

    size_t internal_total = heap_caps_get_total_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    size_t internal_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    size_t internal_used = internal_total >= internal_free ? internal_total - internal_free : 0;

    size_t psram_total = heap_caps_get_total_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    size_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    size_t psram_used = psram_total >= psram_free ? psram_total - psram_free : 0;

    uint64_t sd_total = 0;
    uint64_t sd_free = 0;
    bool sd_mounted = (App_SD_Card_Get_Usage(&sd_total, &sd_free) == ESP_OK);
    uint64_t sd_used = (sd_mounted && sd_total >= sd_free) ? (sd_total - sd_free) : 0;

    App_Es8311_Status_t audio;
    App_Es8311_Get_Status(&audio);

    char json[1280];
    int len = snprintf(json, sizeof(json),
        "{\"ip\":\"" IPSTR "\",\"uptime_seconds\":%lld,"
        "\"wifi_connected\":%s,\"wifi_rssi\":%d,"
        "\"internal_total\":%llu,\"internal_used\":%llu,\"internal_free\":%llu,"
        "\"psram_total\":%llu,\"psram_used\":%llu,\"psram_free\":%llu,"
        "\"sd_mounted\":%s,\"sd_total\":%llu,\"sd_used\":%llu,\"sd_free\":%llu,"
        "\"player_state\":%d,\"current_song\":\"%s\",\"volume\":%u,\"muted\":%s}",
        IP2STR(&info.ip), (long long)(esp_timer_get_time() / 1000000),
        wifi_connected ? "true" : "false", wifi_connected ? ap.rssi : 0,
        (unsigned long long)internal_total, (unsigned long long)internal_used,
        (unsigned long long)internal_free,
        (unsigned long long)psram_total, (unsigned long long)psram_used,
        (unsigned long long)psram_free,
        sd_mounted ? "true" : "false", (unsigned long long)sd_total,
        (unsigned long long)sd_used, (unsigned long long)sd_free,
        (int)audio.state, audio.song, (unsigned)audio.volume,
        audio.muted ? "true" : "false");
    if (len < 0 || len >= (int)sizeof(json)) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "Status buffer too small");
    }
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, json, len);
}

static esp_err_t app_web_audio_error(httpd_req_t *req, const char *status, const char *message)
{
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_sendstr(req, message);
    // 请求体可能未读完，关闭本次连接，避免复用该 socket。
    return ESP_FAIL;
}

static int app_web_hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static bool app_web_audio_name(httpd_req_t *req, char name[APP_SD_CARD_NAME_MAX + 1])
{
    char encoded[3 * APP_SD_CARD_NAME_MAX + 1];
    if (httpd_req_get_hdr_value_str(req, "X-Audio-Filename", encoded, sizeof(encoded)) != ESP_OK) {
        return false;
    }
    size_t length = 0;
    for (const char *p = encoded; *p != '\0'; ++p) {
        unsigned char c = *p;
        if (c == '%') {
            if (p[1] == '\0' || p[2] == '\0') return false;
            int hi = app_web_hex_digit(p[1]);
            int lo = app_web_hex_digit(p[2]);
            if (hi < 0 || lo < 0) return false;
            c = (unsigned char)((hi << 4) | lo);
            p += 2;
        }
        if (length == APP_SD_CARD_NAME_MAX || c == '\0') {
            return false;
        }
        name[length++] = (char)c;
    }
    name[length] = '\0';
    return length > 4 && strcasecmp(name + length - 4, ".wav") == 0;
}

static esp_err_t app_web_audio_post(httpd_req_t *req)
{
    char content_type[24];
    if (httpd_req_get_hdr_value_str(req, "Content-Type", content_type, sizeof(content_type)) != ESP_OK ||
        strcmp(content_type, "audio/wav") != 0) {
        return app_web_audio_error(req, "415 Unsupported Media Type", "请从网页上传 WAV。");
    }
    if (req->content_len > AUDIO_MAX_SIZE) {
        return app_web_audio_error(req, "413 Content Too Large", "WAV 文件不能超过 64 MiB。");
    }
    char name[APP_SD_CARD_NAME_MAX + 1];
    if (!app_web_audio_name(req, name)) {
        return app_web_audio_error(req, "400 Bad Request", "文件名无效：必须以 .wav 结尾，UTF-8 长度最多 120 字节。");
    }
    char header[12];
    if (req->content_len < sizeof(header)) {
        return app_web_audio_error(req, "400 Bad Request", "WAV 文件头不完整。");
    }
    for (size_t read = 0; read < sizeof(header);) {
        int len = httpd_req_recv(req, header + read, sizeof(header) - read);
        if (len <= 0) {
            return app_web_audio_error(req, "400 Bad Request", "读取 WAV 文件头时连接中断或超时。");
        }
        read += len;
    }
    if (memcmp(header, "RIFF", 4) != 0 || memcmp(header + 8, "WAVE", 4) != 0) {
        return app_web_audio_error(req, "400 Bad Request", "文件不是 RIFF/WAVE 格式。");
    }
    char *buf = malloc(AUDIO_BLOCK_SIZE);
    if (buf == NULL) {
        return app_web_audio_error(req, "503 Service Unavailable", "无法分配上传缓冲区。");
    }
    esp_err_t ret = App_SD_Card_Write_Begin(name);
    if (ret != ESP_OK) {
        free(buf);
        if (ret == ESP_ERR_INVALID_STATE) {
            return app_web_audio_error(req, "503 Service Unavailable", "SD 卡未挂载，请检查卡和 FAT32 文件系统后重启设备。");
        }
        if (ret == ESP_ERR_TIMEOUT) {
            return app_web_audio_error(req, "503 Service Unavailable", "SD 卡正在写入，请稍后重试。");
        }
        if (ret == ESP_ERR_INVALID_ARG) {
            return app_web_audio_error(req, "400 Bad Request", "文件名含有不允许的字符。");
        }
        return app_web_audio_error(req, "500 Internal Server Error", "无法在 SD 卡上创建临时文件。");
    }

    bool received = true;
    ret = App_SD_Card_Write_Chunk(header, sizeof(header));
    size_t remaining = req->content_len - sizeof(header);
    while (ret == ESP_OK && remaining > 0) {
        size_t count = remaining < AUDIO_BLOCK_SIZE ? remaining : AUDIO_BLOCK_SIZE;
        int len = httpd_req_recv(req, buf, count);
        if (len <= 0) {
            received = false;
            break;
        }
        ret = App_SD_Card_Write_Chunk(buf, (size_t)len);
        remaining -= len;
    }
    free(buf);

    if (!received) {
        App_SD_Card_Write_Abort();
        return app_web_audio_error(req, "400 Bad Request", "上传中断或超时，文件未保存。");
    }
    if (ret != ESP_OK) {
        App_SD_Card_Write_Abort();
        return app_web_audio_error(req, "500 Internal Server Error", "写入失败，请检查 SD 卡空间和状态。");
    }
    if (App_SD_Card_Write_Commit() != ESP_OK) {
        return app_web_audio_error(req, "500 Internal Server Error", "保存失败，请检查 SD 卡空间和状态。");
    }
    httpd_resp_set_status(req, "201 Created");
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    return httpd_resp_sendstr(req, name);
}

esp_err_t App_Web_Start(void)
{
    if (s_server != NULL) {
        return ESP_OK;
    }
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    esp_err_t err = httpd_start(&s_server, &config);
    if (err != ESP_OK) {
        s_server = NULL;
        return err;
    }
    const httpd_uri_t index = {
        .uri = "/", .method = HTTP_GET, .handler = app_web_index_get,
    };
    const httpd_uri_t status = {
        .uri = "/api/status", .method = HTTP_GET, .handler = app_web_status_get,
    };
    const httpd_uri_t audio = {
        .uri = "/api/audio", .method = HTTP_POST, .handler = app_web_audio_post,
    };
    err = httpd_register_uri_handler(s_server, &index);
    if (err == ESP_OK) {
        err = httpd_register_uri_handler(s_server, &status);
    }
    if (err == ESP_OK) {
        err = httpd_register_uri_handler(s_server, &audio);
    }
    if (err != ESP_OK) {
        App_Web_Stop();
        return err;
    }
    ESP_LOGI(TAG, "HTTP server ready on port 80");
    return ESP_OK;
}

void App_Web_Stop(void)
{
    if (s_server != NULL) {
        esp_err_t err = httpd_stop(s_server);
        if (err == ESP_OK) {
            s_server = NULL;
        } else {
            ESP_LOGE(TAG, "Stop server: %s", esp_err_to_name(err));
        }
    }
}