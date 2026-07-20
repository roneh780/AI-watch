/**
 * @file main.c
 * @brief AI 提醒手表主程序
 * 
 * 基于 ESP-IDF v6.0，整合三个独立组件：
 * 1. lcd_st7735s - ST7735S 1.8寸 SPI 彩屏驱动（含文字绘制功能）
 * 2. vibrator - 微型震动马达驱动
 * 3. http_watch - WiFi+HTTP 提醒服务 + SNTP 时间同步
 * 
 * 功能流程：
 * 1. 初始化震动马达、LCD 屏幕、WiFi+HTTP 服务（含 SNTP 时间同步）
 * 2. 启动手表任务（watch_task），持续显示当前时间、日期、星期
 * 3. 启动提醒任务（alert_task），等待提醒信号
 * 4. 收到 /ai_done 请求时：
 *    - 触发震动马达执行 3 次短震提醒踩踩踩踩踩
 *    - 屏幕显示蓝色背景+"AI TASK DONE"/"Task Finished" + 倒计时
 *    - 倒计时结束后自动回到时间显示状态
 * 
 * 任务架构：
 * - watch_task: 优先级 3，栈大小 4096 字节，每秒刷新时间显示
 * - alert_task: 优先级 5，栈大小 4096 字节，处理提醒逻辑
 * 
 * 状态协调：
 * - alert_active: 提醒活动标志，watch_task 检测到此标志时暂停刷新
 * - alert_reset: 重置标志，用于在提醒期间收到新提醒时重置倒计时
 */

#include <stdio.h>
#include <string.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "lcd_st7735s.h"
#include "vibrator.h"
#include "http_watch.h"
#include "buzzer.h"

#define TAG "AI_WATCH_MAIN"

/* 颜色定义 */
#define COLOR_BLACK   0x0000
#define COLOR_WHITE   0xFFFF
#define COLOR_BLUE    0x001F
#define COLOR_RED     0xF800
#define COLOR_GREEN   0x07E0
#define COLOR_YELLOW  0xFFE0
#define COLOR_CYAN    0x07FF
#define COLOR_MAGENTA 0xF81F
#define COLOR_ORANGE  0xFC00

/* 提醒显示时长（秒） */
#define ALERT_DURATION_SEC  5

/* 全局任务句柄 */
static TaskHandle_t watch_task_handle = NULL;
static TaskHandle_t alert_task_handle = NULL;

/* 状态标志 */
static volatile bool alert_active = false;
static volatile bool alert_reset = false;

/* 星期名称数组 */
const char *weekday_names[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

/**
 * @brief 绘制手表风格边框
 */
static void draw_watch_border(void)
{
    uint16_t border_color = COLOR_GREEN;
    
    for (int i = 0; i < 4; i++) {
        lcd_draw_point(i, 0, border_color);
        lcd_draw_point(LCD_WIDTH - 1 - i, 0, border_color);
        lcd_draw_point(i, LCD_HEIGHT - 1, border_color);
        lcd_draw_point(LCD_WIDTH - 1 - i, LCD_HEIGHT - 1, border_color);
    }
    
    for (int i = 0; i < 4; i++) {
        lcd_draw_point(0, i, border_color);
        lcd_draw_point(0, LCD_HEIGHT - 1 - i, border_color);
        lcd_draw_point(LCD_WIDTH - 1, i, border_color);
        lcd_draw_point(LCD_WIDTH - 1, LCD_HEIGHT - 1 - i, border_color);
    }
}

/**
 * @brief 绘制状态栏（WiFi 图标、电池图标）
 * 
 * @param wifi_connected WiFi 连接状态
 */
static void draw_status_bar(bool wifi_connected)
{
    uint16_t status_y = 2;
    
    if (wifi_connected) {
        lcd_draw_string(2, status_y, "WiFi", COLOR_GREEN, COLOR_BLACK);
    } else {
        lcd_draw_string(2, status_y, "WiFi", COLOR_RED, COLOR_BLACK);
    }
    
    lcd_draw_string(LCD_WIDTH - 24, status_y, "BAT", COLOR_GREEN, COLOR_BLACK);
}

/**
 * @brief 手表时间显示任务
 * 
 * 持续显示当前时间、日期、星期，每秒刷新一次
 * 当 alert_active 为 true 时暂停刷新
 */
static void watch_task(void *arg)
{
    ESP_LOGI(TAG, "[WATCH] Task started, stack size: 4096 bytes");
    
    char time_str[32];
    char date_str[32];
    char weekday_str[8];
    time_t now;
    struct tm timeinfo;
    bool wifi_connected = false;
    
    while (1) {
        if (alert_active) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        
        now = time(NULL);
        localtime_r(&now, &timeinfo);
        
        strftime(time_str, sizeof(time_str), "%H:%M:%S", &timeinfo);
        strftime(date_str, sizeof(date_str), "%Y-%m-%d", &timeinfo);
        
        if (timeinfo.tm_wday >= 0 && timeinfo.tm_wday <= 6) {
            strcpy(weekday_str, weekday_names[timeinfo.tm_wday]);
        } else {
            strcpy(weekday_str, "???");
        }
        
        ESP_LOGD(TAG, "[WATCH] Time: %s, Date: %s, Weekday: %s", time_str, date_str, weekday_str);
        
        uint16_t time_len = strlen(time_str) * 8;
        uint16_t date_len = strlen(date_str) * 8;
        uint16_t weekday_len = strlen(weekday_str) * 8;
        
        uint16_t time_x = (LCD_WIDTH - time_len) / 2;
        uint16_t date_x = (LCD_WIDTH - date_len) / 2;
        uint16_t weekday_x = (LCD_WIDTH - weekday_len) / 2;
        
        uint16_t time_y = (LCD_HEIGHT - 48) / 2;
        uint16_t date_y = time_y + 18;
        uint16_t weekday_y = date_y + 18;
        
        lcd_fill(COLOR_BLACK);
        
        draw_watch_border();
        
        draw_status_bar(wifi_connected);
        
        lcd_draw_string(time_x, time_y, time_str, COLOR_WHITE, COLOR_BLACK);
        
        lcd_draw_string(date_x, date_y, date_str, COLOR_GREEN, COLOR_BLACK);
        
        lcd_draw_string(weekday_x, weekday_y, weekday_str, COLOR_YELLOW, COLOR_BLACK);
        
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

/**
 * @brief 提醒任务
 * 
 * 收到提醒信号后：
 * 1. 设置 alert_active = true（暂停手表时间显示）
 * 2. 启动震动
 * 3. 显示蓝色背景 + 两行白字 + 倒计时
 * 4. 倒计时结束后设置 alert_active = false（恢复手表时间显示）
 */
static void alert_task(void *arg)
{
    ESP_LOGI(TAG, "[ALERT] Task started, stack size: 4096 bytes");
    
    char countdown_str[16];
    
    while (1) {
        ESP_LOGI(TAG, "[ALERT] Task waiting for notification...");
        
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        
        ESP_LOGI(TAG, "[ALERT] 收到提醒信号");
        
        alert_active = true;
        alert_reset = false;
        
        ESP_LOGI(TAG, "[ALERT] 启动震动");
        vibrator_alert();
        
        ESP_LOGI(TAG, "[ALERT] 填充蓝色背景（0x001F）");
        lcd_fill(COLOR_BLUE);
        ESP_LOGI(TAG, "[ALERT] 底色填充完成");
        
        vTaskDelay(pdMS_TO_TICKS(20));
        
        uint16_t line1_y = (LCD_HEIGHT - 48) / 2;
        uint16_t line2_y = line1_y + 16;
        uint16_t line3_y = line1_y + 32;
        
        uint16_t line1_x = (LCD_WIDTH - strlen("AI TASK DONE") * 8) / 2;
        uint16_t line2_x = (LCD_WIDTH - strlen("Task Finished") * 8) / 2;
        
        ESP_LOGI(TAG, "[ALERT] 绘制文字：第一行 (%d,%d), 第二行 (%d,%d)", line1_x, line1_y, line2_x, line2_y);
        lcd_draw_string(line1_x, line1_y, "AI TASK DONE", COLOR_WHITE, COLOR_BLUE);
        lcd_draw_string(line2_x, line2_y, "Task Finished", COLOR_WHITE, COLOR_BLUE);
        ESP_LOGI(TAG, "[ALERT] 文字绘制完成");
        
        ESP_LOGI(TAG, "[ALERT] 开始 %d 秒倒计时", ALERT_DURATION_SEC);
        
        for (int i = ALERT_DURATION_SEC; i > 0; i--) {
            if (alert_reset) {
                ESP_LOGI(TAG, "[ALERT] 收到新提醒，重置倒计时");
                alert_reset = false;
                i = ALERT_DURATION_SEC;
            }
            
            snprintf(countdown_str, sizeof(countdown_str), "%d SEC", i);
            
            uint16_t countdown_x = (LCD_WIDTH - strlen(countdown_str) * 8) / 2;
            
            lcd_draw_string(countdown_x, line3_y, countdown_str, COLOR_YELLOW, COLOR_BLUE);
            
            ESP_LOGI(TAG, "[ALERT] 倒计时: %d 秒", i);
            
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
        
        ESP_LOGI(TAG, "[ALERT] 倒计时结束");
        
        alert_active = false;
        
        ESP_LOGI(TAG, "[ALERT] 提醒结束，恢复手表时间显示");
    }
}

/**
 * @brief HTTP 提醒回调函数
 * 
 * 收到 /ai_done 请求时触发此回调
 * 仅发送任务通知，不执行任何绘制或延时操作
 */
static void alert_callback(void)
{
    ESP_LOGI(TAG, "[ALERT] Callback received");
    
    if (alert_task_handle != NULL) {
        ESP_LOGI(TAG, "[ALERT] 发送任务通知");
        xTaskNotifyGive(alert_task_handle);
        
        if (alert_active) {
            ESP_LOGI(TAG, "[ALERT] 上一次提醒未结束，重置计时");
            alert_reset = true;
        }
    } else {
        ESP_LOGE(TAG, "[ALERT] Alert task handle is NULL, cannot send notification");
    }
}

/**
 * @brief 应用程序入口函数
 * 
 * 初始化所有组件并启动任务
 */
void app_main(void)
{
    ESP_LOGI(TAG, "AI Watch main program starting");
    
    ESP_LOGI(TAG, "[INIT] Initializing vibrator...");
    vibrator_init();
    ESP_LOGI(TAG, "[INIT] Vibrator initialized on GPIO48");
    
    ESP_LOGI(TAG, "[INIT] Initializing buzzer...");
    buzzer_init();
    ESP_LOGI(TAG, "[INIT] Buzzer initialized on GPIO4");
    
    ESP_LOGI(TAG, "[INIT] Initializing LCD...");
    lcd_init();
    ESP_LOGI(TAG, "[INIT] LCD initialized");
    
    ESP_LOGI(TAG, "[INIT] Running LCD test display...");
    lcd_test_display();
    vTaskDelay(pdMS_TO_TICKS(2000));
    lcd_fill(COLOR_BLACK);
    ESP_LOGI(TAG, "[INIT] LCD test completed, screen cleared");
    
    ESP_LOGI(TAG, "[INIT] Creating watch task...");
    BaseType_t watch_ret = xTaskCreate(watch_task, "watch_task", 4096, NULL, 3, &watch_task_handle);
    if (watch_ret == pdPASS) {
        ESP_LOGI(TAG, "[INIT] Watch task created successfully");
    } else {
        ESP_LOGE(TAG, "[INIT] Failed to create watch task");
    }
    
    ESP_LOGI(TAG, "[INIT] Creating alert task...");
    BaseType_t alert_ret = xTaskCreate(alert_task, "alert_task", 4096, NULL, 5, &alert_task_handle);
    if (alert_ret == pdPASS) {
        ESP_LOGI(TAG, "[INIT] Alert task created successfully");
    } else {
        ESP_LOGE(TAG, "[INIT] Failed to create alert task");
    }
    
    ESP_LOGI(TAG, "[INIT] Registering alert callback...");
    http_set_alert_callback(alert_callback);
    ESP_LOGI(TAG, "[INIT] Alert callback registered");
    
    ESP_LOGI(TAG, "[INIT] Initializing HTTP watch...");
    http_watch_init();
    ESP_LOGI(TAG, "[INIT] HTTP watch initialized");
    
    ESP_LOGI(TAG, "AI Watch is ready, waiting for alerts...");
    
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}