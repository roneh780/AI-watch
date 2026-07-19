/**
 * @file buzzer.c
 * @brief ESP32-S3 动圈喇叭驱动组件
 * 
 * 硬件配置：GPIO4 → S8050 三极管 → 8Ω 动圈喇叭
 * 动圈喇叭特性：需要交流PWM波形驱动，DC直流只能产生冲击声
 * 
 * ESP-IDF v6.0 LEDC API 使用标准方式
 */

#include "buzzer.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define TAG "BUZZER"

#define BUZZER_PIN          GPIO_NUM_4
#define BUZZER_LEDC_MODE    LEDC_LOW_SPEED_MODE
#define BUZZER_LEDC_TIMER   LEDC_TIMER_0
#define BUZZER_LEDC_CHANNEL LEDC_CHANNEL_0
#define BUZZER_LEDC_RESOLUTION LEDC_TIMER_10_BIT

#define BUZZER_MAX_DUTY     ((1 << 10) - 1)
#define BUZZER_HALF_DUTY    (BUZZER_MAX_DUTY / 2)

#define BUZZER_FREQ_MIN     800
#define BUZZER_FREQ_MAX     2000

static bool buzzer_initialized = false;

/*
 * 音符频率参考表（标准音高 A4=440Hz）
 * 
 * 低音区 (小字一组)：
 * 1(Do) = 262Hz    2(Re) = 294Hz    3(Mi) = 330Hz    4(Fa) = 349Hz
 * 5(Sol) = 392Hz   6(La) = 440Hz    7(Si) = 494Hz
 * 
 * 中音区 (小字二组)：
 * 1(Do) = 523Hz    2(Re) = 587Hz    3(Mi) = 659Hz    4(Fa) = 698Hz
 * 5(Sol) = 784Hz   6(La) = 880Hz    7(Si) = 988Hz
 * 
 * 高音区 (小字三组)：
 * 1(Do) = 1047Hz   2(Re) = 1175Hz   3(Mi) = 1319Hz   4(Fa) = 1397Hz
 * 5(Sol) = 1568Hz  6(La) = 1760Hz   7(Si) = 1967Hz
 */

#define NOTE_REST   0

#define NOTE_C4     262
#define NOTE_D4     294
#define NOTE_E4     330
#define NOTE_F4     349
#define NOTE_G4     392
#define NOTE_A4     440
#define NOTE_B4     494

#define NOTE_C5     523
#define NOTE_D5     587
#define NOTE_E5     659
#define NOTE_F5     698
#define NOTE_G5     784
#define NOTE_A5     880
#define NOTE_B5     988

#define NOTE_C6     1047
#define NOTE_D6     1175
#define NOTE_E6     1319
#define NOTE_F6     1397
#define NOTE_G6     1568
#define NOTE_A6     1760
#define NOTE_B6     1967

static const uint16_t startup_song_freq[] = {
    NOTE_C5, NOTE_E5, NOTE_G5, NOTE_C6, NOTE_G5, NOTE_E5, NOTE_C5, NOTE_REST,
};

static const uint16_t startup_song_delay[] = {
    200, 200, 200, 300, 200, 200, 300, 100,
};

static const uint16_t startup_song_count = sizeof(startup_song_freq) / sizeof(startup_song_freq[0]);

void buzzer_init(void)
{
    ESP_LOGI(TAG, "========== BUZZER INITIALIZATION START ==========");

    ESP_LOGI(TAG, "[STEP 1] gpio_reset_pin(GPIO4) - Release default TOUCH2 function");
    gpio_reset_pin(BUZZER_PIN);
    ESP_LOGI(TAG, "         GPIO4 reset complete");

    ESP_LOGI(TAG, "[STEP 2] ledc_timer_config() - Configure LEDC Timer 0");
    ledc_timer_config_t timer_cfg = {0};
    timer_cfg.speed_mode = BUZZER_LEDC_MODE;
    timer_cfg.timer_num = BUZZER_LEDC_TIMER;
    timer_cfg.duty_resolution = BUZZER_LEDC_RESOLUTION;
    timer_cfg.freq_hz = 1000;
    timer_cfg.clk_cfg = LEDC_AUTO_CLK;
    esp_err_t ret = ledc_timer_config(&timer_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "         ERROR: Failed to config LEDC timer! err=%d", ret);
        return;
    }
    ESP_LOGI(TAG, "         Timer 0 configured: LOW speed, 10-bit, 1000Hz");

    ESP_LOGI(TAG, "[STEP 3] ledc_channel_config() - Configure LEDC Channel 0 with GPIO4");
    ledc_channel_config_t channel_cfg = {0};
    channel_cfg.speed_mode = BUZZER_LEDC_MODE;
    channel_cfg.channel = BUZZER_LEDC_CHANNEL;
    channel_cfg.timer_sel = BUZZER_LEDC_TIMER;
    channel_cfg.gpio_num = BUZZER_PIN;
    channel_cfg.duty = 0;
    channel_cfg.hpoint = 0;
    ret = ledc_channel_config(&channel_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "         ERROR: Failed to config LEDC channel! err=%d", ret);
        return;
    }
    ESP_LOGI(TAG, "         Channel 0 configured: GPIO4 bound, duty=0");

    ESP_LOGI(TAG, "[STEP 4] ledc_fade_func_install(0)");
    ledc_fade_func_install(0);
    ESP_LOGI(TAG, "         Fade function installed");

    buzzer_initialized = true;
    ESP_LOGI(TAG, "========== BUZZER INITIALIZATION COMPLETE ==========");

    ESP_LOGI(TAG, "========== POWER-ON SELF TEST ==========");
    ESP_LOGI(TAG, "         Playing startup melody...");
    buzzer_play_song(startup_song_freq, startup_song_delay, startup_song_count);
    ESP_LOGI(TAG, "         Self test completed");
}

void buzzer_tone(uint16_t freq)
{
    if (!buzzer_initialized) {
        ESP_LOGW(TAG, "WARNING: Buzzer not initialized!");
        return;
    }

    if (freq < BUZZER_FREQ_MIN) freq = BUZZER_FREQ_MIN;
    if (freq > BUZZER_FREQ_MAX) freq = BUZZER_FREQ_MAX;

    ESP_LOGI(TAG, "buzzer_tone(freq=%d Hz)", freq);

    esp_err_t ret = ledc_set_freq(BUZZER_LEDC_MODE, BUZZER_LEDC_TIMER, freq);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "ERROR: Failed to set frequency! err=%d", ret);
        return;
    }

    ledc_set_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL, BUZZER_HALF_DUTY);
    ledc_update_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL);

    uint32_t actual_duty = ledc_get_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL);
    ESP_LOGI(TAG, "Duty set: %d/%d (%.1f%%)", actual_duty, BUZZER_MAX_DUTY, (float)actual_duty / BUZZER_MAX_DUTY * 100);
}

void buzzer_off(void)
{
    if (!buzzer_initialized) {
        ESP_LOGW(TAG, "WARNING: Buzzer not initialized!");
        return;
    }

    ESP_LOGI(TAG, "buzzer_off()");
    ledc_set_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL, 0);
    ledc_update_duty(BUZZER_LEDC_MODE, BUZZER_LEDC_CHANNEL);
}

void buzzer_alert_success(void)
{
    if (!buzzer_initialized) {
        ESP_LOGW(TAG, "WARNING: Buzzer not initialized!");
        return;
    }

    ESP_LOGI(TAG, "buzzer_alert_success()");
    buzzer_tone(1200);
    vTaskDelay(pdMS_TO_TICKS(100));
    buzzer_tone(1500);
    vTaskDelay(pdMS_TO_TICKS(100));
    buzzer_off();
}

void buzzer_play_song(const uint16_t *note_freq, const uint16_t *note_delay, uint16_t note_count)
{
    if (!buzzer_initialized) {
        ESP_LOGW(TAG, "WARNING: Buzzer not initialized!");
        return;
    }

    if (note_freq == NULL || note_delay == NULL || note_count == 0) {
        ESP_LOGW(TAG, "WARNING: Invalid song parameters!");
        return;
    }

    ESP_LOGI(TAG, "buzzer_play_song(note_count=%d)", note_count);

    for (uint16_t i = 0; i < note_count; i++) {
        uint16_t freq = note_freq[i];
        uint16_t delay = note_delay[i];

        if (freq == NOTE_REST) {
            ESP_LOGI(TAG, "  [%d] REST (delay=%dms)", i, delay);
            buzzer_off();
        } else {
            ESP_LOGI(TAG, "  [%d] NOTE: %d Hz (delay=%dms)", i, freq, delay);
            buzzer_tone(freq);
        }

        vTaskDelay(pdMS_TO_TICKS(delay));

        if (freq != NOTE_REST) {
            buzzer_off();
            vTaskDelay(pdMS_TO_TICKS(30));
        }
    }

    buzzer_off();
    ESP_LOGI(TAG, "Song playback completed");
}