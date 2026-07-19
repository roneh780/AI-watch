/**
 * @file http_watch.c
 * @brief WiFi+HTTP 提醒服务组件
 * 
 * 基于 ESP-IDF v6.0，实现 WiFi STA 连接 + HTTP 服务器 + SNTP 时间同步功能
 * 用于接收电脑端的 AI 任务提醒通知，并同步网络时间
 * 
 * 功能特性：
 * - WiFi 账号密码通过宏定义配置（http_watch.h）
 * - 支持断线自动重连
 * - 连接成功后串口打印设备的局域网 IP 地址
 * - 启动端口 80 的 HTTP 服务器
 * - 注册 GET 接口 /ai_done，收到请求后触发回调函数
 * - 集成 SNTP 时间同步，获取网络时间
 * 
 * 依赖组件：
 * - esp_wifi
 * - esp_http_server
 * - nvs_flash
 * - esp_netif
 * - esp_event
 * - lwip (SNTP)
 */

#include <string.h>
#include "http_watch.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "lwip/err.h"
#include "lwip/sys.h"
#include "esp_http_server.h"
#include "lwip/apps/sntp.h"
#include "time.h"

#define TAG "HTTP_WATCH"

#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1

static EventGroupHandle_t s_wifi_event_group;
static int s_retry_num = 0;
static void (*s_alert_callback)(void) = NULL;
static httpd_handle_t s_httpd = NULL;

static void http_sntp_init(void)
{
    ESP_LOGI(TAG, "Initializing SNTP");
    
    setenv("TZ", TIMEZONE, 1);
    tzset();
    
    sntp_setoperatingmode(SNTP_OPMODE_POLL);
    sntp_setservername(0, SNTP_SERVER1);
    sntp_setservername(1, SNTP_SERVER2);
    sntp_setservername(2, SNTP_SERVER3);
    
    sntp_init();
    
    ESP_LOGI(TAG, "SNTP initialized, servers: %s, %s, %s", SNTP_SERVER1, SNTP_SERVER2, SNTP_SERVER3);
}

static esp_err_t ai_done_handler(httpd_req_t *req)
{
    const char *response = "OK";
    
    httpd_resp_send(req, response, strlen(response));
    
    if (s_alert_callback != NULL) {
        s_alert_callback();
    }
    
    ESP_LOGI(TAG, "Received /ai_done request");
    
    return ESP_OK;
}

static httpd_uri_t ai_done_uri = {
    .uri = "/ai_done",
    .method = HTTP_GET,
    .handler = ai_done_handler,
    .user_ctx = NULL,
};

static void start_http_server(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    
    ESP_LOGI(TAG, "Starting HTTP server on port: '%d'", config.server_port);
    
    if (httpd_start(&s_httpd, &config) == ESP_OK) {
        httpd_register_uri_handler(s_httpd, &ai_done_uri);
        ESP_LOGI(TAG, "HTTP server started, registered /ai_done endpoint");
    } else {
        ESP_LOGE(TAG, "Failed to start HTTP server");
    }
}

static void stop_http_server(void)
{
    if (s_httpd != NULL) {
        httpd_stop(s_httpd);
        s_httpd = NULL;
        ESP_LOGI(TAG, "HTTP server stopped");
    }
}

static void event_handler(void* arg, esp_event_base_t event_base,
                          int32_t event_id, void* event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        stop_http_server();
        
        s_retry_num++;
        ESP_LOGI(TAG, "retry to connect to the AP (%d)", s_retry_num);
        
        esp_wifi_connect();
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t* event = (ip_event_got_ip_t*) event_data;
        
        ESP_LOGI(TAG, "got ip:" IPSTR, IP2STR(&event->ip_info.ip));
        
        s_retry_num = 0;
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
        
        start_http_server();
        
        http_sntp_init();
    }
}

void http_watch_init(void)
{
    esp_err_t ret;
    
    ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
    
    s_wifi_event_group = xEventGroupCreate();
    
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    
    esp_netif_create_default_wifi_sta();
    
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    
    esp_event_handler_instance_t instance_any_id;
    esp_event_handler_instance_t instance_got_ip;
    
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT,
                                                        ESP_EVENT_ANY_ID,
                                                        &event_handler,
                                                        NULL,
                                                        &instance_any_id));
    
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT,
                                                        IP_EVENT_STA_GOT_IP,
                                                        &event_handler,
                                                        NULL,
                                                        &instance_got_ip));
    
    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASSWORD,
            .threshold.authmode = WIFI_AUTH_WPA2_PSK,
        },
    };
    
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());
    
    ESP_LOGI(TAG, "HTTP watch initialized");
}

void http_set_alert_callback(void (*cb)(void))
{
    s_alert_callback = cb;
    
    ESP_LOGI(TAG, "Alert callback registered");
}