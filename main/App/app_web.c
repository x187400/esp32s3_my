#include "app_web.h"

#include <stdio.h>
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"

static const char *TAG = "App_Web";
static httpd_handle_t s_server;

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

    char json[256];
    int len = snprintf(json, sizeof(json),
        "{\"ip\":\"" IPSTR "\",\"uptime_seconds\":%lld,"
        "\"internal_free\":%u,\"psram_free\":%u}",
        IP2STR(&info.ip), (long long)(esp_timer_get_time() / 1000000),
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    if (len < 0 || len >= (int)sizeof(json)) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "Status buffer too small");
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, json, len);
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
    err = httpd_register_uri_handler(s_server, &index);
    if (err == ESP_OK) {
        err = httpd_register_uri_handler(s_server, &status);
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