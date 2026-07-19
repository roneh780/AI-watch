/**
 * @file vibrator.c
 * @brief 微型震动马达驱动组件
 * 
 * 基于 ESP-IDF v6.0，控制微型震动马达的振动
 * 马达正极接 GPIO48，高电平触发振动
 */

#include "vibrator.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define TAG "VIBRATOR"

#define VIBRATOR_PIN GPIO_NUM_48

void vibrator_init(void)
{
    gpio_reset_pin(VIBRATOR_PIN);
    
    gpio_config_t gpio_cfg = {
        .pin_bit_mask = (1ULL << VIBRATOR_PIN),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&gpio_cfg);
    
    gpio_set_level(VIBRATOR_PIN, 0);
    
    ESP_LOGI(TAG, "Vibrator initialized on GPIO48");
}

/**
 * @brief 震动一次指定时间
 * 
 * @param ms 震动持续时间（毫秒）
 */
void vibrator_once(uint16_t ms)
{
    /* 拉高 GPIO，触发震动 */
    gpio_set_level(VIBRATOR_PIN, 1);
    
    /* 等待指定时间 */
    vTaskDelay(pdMS_TO_TICKS(ms));
    
    /* 拉低 GPIO，停止震动 */
    gpio_set_level(VIBRATOR_PIN, 0);
}

/**
 * @brief 标准提醒震动模式
 * 
 * 短震 3 次，每次 200ms，间隔 200ms
 */
void vibrator_alert(void)
{
    /* 循环震动 3 次 */
    for (int i = 0; i < 3; i++) {
        /* 拉高 GPIO，触发震动 */
        gpio_set_level(VIBRATOR_PIN, 1);
        
        /* 震动 200ms */
        vTaskDelay(pdMS_TO_TICKS(200));
        
        /* 拉低 GPIO，停止震动 */
        gpio_set_level(VIBRATOR_PIN, 0);
        
        /* 间隔 200ms（最后一次不需要间隔） */
        if (i < 2) {
            vTaskDelay(pdMS_TO_TICKS(200));
        }
    }
}