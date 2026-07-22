/**
 * @file lcd_st7735s.c
 * @brief ST7735S 1.8寸 SPI 彩屏驱动组件
 * 
 * 基于 ESP-IDF v6.0，直接调用 SPI 原生驱动实现，不使用 esp_lcd 官方组件
 * 分辨率：128*160，RGB565 格式
 * 
 * 硬件引脚配置：
 * - SPI 主机：SPI2_HOST
 * - MOSI(SDA)：GPIO11
 * - SCK(SCL)：GPIO12
 * - RST 复位：GPIO13
 * - DC 命令数据脚：GPIO14
 * - CS 片选：GPIO15
 * - BL 背光：GPIO16
 * 011111
 * SPI 时钟：10MHz
 * 
 * 颜色格式说明（RGB565）：
 * - MADCTL=0xC0 时为 RGB 格式
 * - COLOR_BLUE  = 0x001F (R=0, G=0, B=31)
 * - COLOR_RED   = 0xF800 (R=31, G=0, B=0)
 * - COLOR_GREEN = 0x07E0 (R=0, G=63, B=0)
 * - COLOR_WHITE = 0xFFFF (R=31, G=63, B=31)
 * - COLOR_BLACK = 0x0000 (R=0, G=0, B=0)
 */

#include "lcd_st7735s.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* 日志标签 */
#define TAG "LCD_ST7735S"

/* SPI 主机和引脚配置 */
#define LCD_SPI_HOST    SPI2_HOST
#define LCD_SPI_MOSI    GPIO_NUM_11
#define LCD_SPI_SCK     GPIO_NUM_12
#define LCD_RST_PIN     GPIO_NUM_13
#define LCD_DC_PIN      GPIO_NUM_14
#define LCD_CS_PIN      GPIO_NUM_15
#define LCD_BL_PIN      GPIO_NUM_16
#define LCD_SPI_FREQ    10000000

/* SPI 设备句柄 */
static spi_device_handle_t lcd_spi_handle = NULL;

/* 屏幕旋转角度和尺寸 */
static uint8_t lcd_rotation = 0;
static uint16_t lcd_width = LCD_WIDTH;
static uint16_t lcd_height = LCD_HEIGHT;

/* DC 引脚状态定义 */
#define LCD_CMD  0   /* 命令模式 */
#define LCD_DATA 1   /* 数据模式 */

/* 颜色宏定义（RGB565 格式） */
#define COLOR_BLACK   0x0000
#define COLOR_WHITE   0xFFFF
#define COLOR_BLUE    0x001F
#define COLOR_RED     0xF800
#define COLOR_GREEN   0x07E0

/**
 * @brief 通过 SPI 发送一个字节数据
 * 
 * @param data 要发送的数据
 * @param is_data 1 表示数据，0 表示命令
 */
static void lcd_spi_write_byte(uint8_t data, uint8_t is_data)
{
    /* 设置 DC 引脚状态 */
    gpio_set_level(LCD_DC_PIN, is_data);
    
    /* 拉低 CS 片选 */
    gpio_set_level(LCD_CS_PIN, 0);
    
    /* 配置 SPI 事务 */
    spi_transaction_t t = {
        .length = 8,           /* 8 位数据 */
        .tx_buffer = &data,    /* 发送数据缓冲区 */
    };
    
    /* 执行 SPI 传输 */
    spi_device_transmit(lcd_spi_handle, &t);
    
    /* 拉高 CS 片选 */
    gpio_set_level(LCD_CS_PIN, 1);
}

/**
 * @brief 通过 SPI 发送一个 16 位数据（RGB565）
 * 
 * 将 16 位数据拆分为两个字节，按高位到低位顺序发送
 * 
 * @param data 要发送的 16 位数据
 */
static void lcd_spi_write_data16(uint16_t data)
{
    uint8_t buf[2];
    buf[0] = data >> 8;       /* 高字节 */
    buf[1] = data & 0xFF;     /* 低字节 */
    
    /* 设置为数据模式 */
    gpio_set_level(LCD_DC_PIN, LCD_DATA);
    
    /* 拉低 CS 片选 */
    gpio_set_level(LCD_CS_PIN, 0);
    
    /* 配置 SPI 事务 */
    spi_transaction_t t = {
        .length = 16,          /* 16 位数据 */
        .tx_buffer = buf,      /* 发送数据缓冲区 */
    };
    
    /* 执行 SPI 传输 */
    spi_device_transmit(lcd_spi_handle, &t);
    
    /* 拉高 CS 片选 */
    gpio_set_level(LCD_CS_PIN, 1);
}

/**
 * @brief 向 LCD 写入命令
 * 
 * @param cmd 命令字节
 */
static void lcd_write_cmd(uint8_t cmd)
{
    lcd_spi_write_byte(cmd, LCD_CMD);
}

/**
 * @brief 向 LCD 写入数据字节
 * 
 * @param data 数据字节
 */
static void lcd_write_data(uint8_t data)
{
    lcd_spi_write_byte(data, LCD_DATA);
}

/**
 * @brief 向 LCD 写入 16 位数据（RGB565）
 * 
 * @param data 16 位颜色数据
 */
static void lcd_write_data16(uint16_t data)
{
    lcd_spi_write_data16(data);
}

/**
 * @brief 设置 LCD 显示区域（地址窗口）
 * 
 * 设置从 (x0,y0) 到 (x1,y1) 的矩形区域，后续数据将写入此区域
 * 
 * @param x0 起始 X 坐标
 * @param y0 起始 Y 坐标
 * @param x1 结束 X 坐标
 * @param y1 结束 Y 坐标
 */
static void lcd_set_addr(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    ESP_LOGD(TAG, "设置地址窗口: (%d,%d) 到 (%d,%d)", x0, y0, x1, y1);
    
    /* 设置列地址范围 (0x2A) */
    lcd_write_cmd(0x2A);
    lcd_write_data(x0 >> 8);
    lcd_write_data(x0 & 0xFF);
    lcd_write_data(x1 >> 8);
    lcd_write_data(x1 & 0xFF);
    
    /* 设置行地址范围 (0x2B) */
    lcd_write_cmd(0x2B);
    lcd_write_data(y0 >> 8);
    lcd_write_data(y0 & 0xFF);
    lcd_write_data(y1 >> 8);
    lcd_write_data(y1 & 0xFF);
    
    /* 开始写入数据 (0x2C) */
    lcd_write_cmd(0x2C);
}

/**
 * @brief LCD 复位序列
 * 
 * 按照 ST7735S 数据手册要求执行复位操作：
 * 1. RST=1，等待 100ms
 * 2. RST=0，等待 100ms
 * 3. RST=1，等待 100ms
 */
static void lcd_reset(void)
{
    ESP_LOGI(TAG, "LCD 复位序列开始");
    
    gpio_set_level(LCD_RST_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(100));
    
    gpio_set_level(LCD_RST_PIN, 0);
    vTaskDelay(pdMS_TO_TICKS(100));
    
    gpio_set_level(LCD_RST_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(100));
    
    ESP_LOGI(TAG, "LCD 复位序列结束");
}

/**
 * @brief LCD 初始化序列
 * 
 * 按照 ST7735S 数据手册，依次写入初始化命令和参数
 * 包含时钟控制、电压控制、色彩模式、显示开关等配置
 */
static void lcd_init_seq(void)
{
    ESP_LOGI(TAG, "LCD 初始化序列开始");
    
    /* 睡眠退出 (0x11) */
    lcd_write_cmd(0x11);
    vTaskDelay(pdMS_TO_TICKS(120));
    
    /* 帧速率控制 - 正常模式 (0xB1) */
    lcd_write_cmd(0xB1);
    lcd_write_data(0x01);
    lcd_write_data(0x2C);
    lcd_write_data(0x2D);
    
    /* 帧速率控制 - 空闲模式 (0xB2) */
    lcd_write_cmd(0xB2);
    lcd_write_data(0x01);
    lcd_write_data(0x2C);
    lcd_write_data(0x2D);
    
    /* 帧速率控制 - 部分模式 (0xB3) */
    lcd_write_cmd(0xB3);
    lcd_write_data(0x01);
    lcd_write_data(0x2C);
    lcd_write_data(0x2D);
    lcd_write_data(0x01);
    lcd_write_data(0x2C);
    lcd_write_data(0x2D);
    
    /* 显示反转控制 (0xB4) */
    lcd_write_cmd(0xB4);
    lcd_write_data(0x07);
    
    /* 电源控制 1 (0xC0) */
    lcd_write_cmd(0xC0);
    lcd_write_data(0xA2);
    lcd_write_data(0x02);
    lcd_write_data(0x84);
    
    /* 电源控制 2 (0xC1) */
    lcd_write_cmd(0xC1);
    lcd_write_data(0xC5);
    
    /* 电源控制 3 (0xC2) */
    lcd_write_cmd(0xC2);
    lcd_write_data(0x0A);
    lcd_write_data(0x00);
    
    /* 电源控制 4 (0xC3) */
    lcd_write_cmd(0xC3);
    lcd_write_data(0x8A);
    lcd_write_data(0x2A);
    
    /* 电源控制 5 (0xC4) */
    lcd_write_cmd(0xC4);
    lcd_write_data(0x8A);
    lcd_write_data(0xEE);
    
    /* VCOM 控制 (0xC5) */
    lcd_write_cmd(0xC5);
    lcd_write_data(0x0E);
    
    /* 内存数据访问控制 (0x36) */
    lcd_write_cmd(0x36);
    lcd_write_data(0xC0);
    ESP_LOGI(TAG, "MADCTL 设置为 0xC0 (MY=1, RGB 格式)");
    
    /* 接口像素格式 (0x3A) */
    lcd_write_cmd(0x3A);
    lcd_write_data(0x05);
    ESP_LOGI(TAG, "COLMOD 设置为 0x05 (16位 RGB565)");
    
    /* 伽马校正正参数 (0xE0) */
    lcd_write_cmd(0xE0);
    lcd_write_data(0x0F);
    lcd_write_data(0x1A);
    lcd_write_data(0x0F);
    lcd_write_data(0x18);
    lcd_write_data(0x2F);
    lcd_write_data(0x28);
    lcd_write_data(0x20);
    lcd_write_data(0x22);
    lcd_write_data(0x1F);
    lcd_write_data(0x1B);
    lcd_write_data(0x23);
    lcd_write_data(0x37);
    lcd_write_data(0x00);
    lcd_write_data(0x07);
    lcd_write_data(0x02);
    lcd_write_data(0x10);
    
    /* 伽马校正负参数 (0xE1) */
    lcd_write_cmd(0xE1);
    lcd_write_data(0x0F);
    lcd_write_data(0x1B);
    lcd_write_data(0x0F);
    lcd_write_data(0x17);
    lcd_write_data(0x33);
    lcd_write_data(0x2C);
    lcd_write_data(0x29);
    lcd_write_data(0x2E);
    lcd_write_data(0x30);
    lcd_write_data(0x30);
    lcd_write_data(0x39);
    lcd_write_data(0x3F);
    lcd_write_data(0x00);
    lcd_write_data(0x07);
    lcd_write_data(0x03);
    lcd_write_data(0x10);
    
    /* 显示开启 (0x29) */
    lcd_write_cmd(0x29);
    ESP_LOGI(TAG, "显示开启");
    
    ESP_LOGI(TAG, "LCD 初始化序列结束");
}

/**
 * @brief 开启背光
 */
void lcd_backlight_on(void)
{
    gpio_set_level(LCD_BL_PIN, 1);
    ESP_LOGI(TAG, "背光开启");
}

/**
 * @brief 关闭背光
 */
void lcd_backlight_off(void)
{
    gpio_set_level(LCD_BL_PIN, 0);
    ESP_LOGI(TAG, "背光关闭");
}

/**
 * @brief LCD 初始化函数
 * 
 * 执行完整的初始化流程：
 * 1. 配置 GPIO 引脚
 * 2. 初始化 SPI 总线
 * 3. 添加 SPI 设备
 * 4. 执行复位序列
 * 5. 执行初始化序列
 * 6. 填充黑色背景
 * 7. 开启背光
 */
void lcd_init(void)
{
    esp_err_t ret;
    
    ESP_LOGI(TAG, "LCD ST7735S 初始化开始");
    
    /* 配置 GPIO 引脚 */
    gpio_config_t gpio_cfg = {
        .pin_bit_mask = (1ULL << LCD_RST_PIN) | (1ULL << LCD_DC_PIN) | 
                        (1ULL << LCD_CS_PIN) | (1ULL << LCD_BL_PIN),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&gpio_cfg);
    
    /* 设置初始电平 */
    gpio_set_level(LCD_CS_PIN, 1);
    gpio_set_level(LCD_DC_PIN, LCD_CMD);
    gpio_set_level(LCD_RST_PIN, 1);
    gpio_set_level(LCD_BL_PIN, 0);
    
    /* 初始化 SPI 总线 */
    spi_bus_config_t buscfg = {
        .mosi_io_num = LCD_SPI_MOSI,
        .miso_io_num = -1,
        .sclk_io_num = LCD_SPI_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = LCD_WIDTH * LCD_HEIGHT * 2 + 8,
    };
    
    ret = spi_bus_initialize(LCD_SPI_HOST, &buscfg, SPI_DMA_CH_AUTO);
    ESP_ERROR_CHECK(ret);
    ESP_LOGI(TAG, "SPI 总线初始化完成");
    
    /* 添加 SPI 设备 */
    spi_device_interface_config_t devcfg = {
        .clock_speed_hz = LCD_SPI_FREQ,
        .mode = 0,
        .spics_io_num = -1,
        .queue_size = 7,
        .pre_cb = NULL,
    };
    
    ret = spi_bus_add_device(LCD_SPI_HOST, &devcfg, &lcd_spi_handle);
    ESP_ERROR_CHECK(ret);
    ESP_LOGI(TAG, "SPI 设备添加完成, handle=%p", lcd_spi_handle);
    
    /* 执行复位和初始化序列 */
    lcd_reset();
    lcd_init_seq();
    lcd_fill(COLOR_BLACK);
    lcd_backlight_on();
    
    ESP_LOGI(TAG, "LCD ST7735S 初始化成功, RGB 模式");
    ESP_LOGI(TAG, "屏幕尺寸: %dx%d", lcd_width, lcd_height);
    ESP_LOGI(TAG, "颜色值: BLACK=0x%04X, WHITE=0x%04X, BLUE=0x%04X, RED=0x%04X, GREEN=0x%04X", 
             COLOR_BLACK, COLOR_WHITE, COLOR_BLUE, COLOR_RED, COLOR_GREEN);
}

/**
 * @brief 全屏填充指定颜色
 * 
 * @param color 填充颜色（RGB565）
 */
void lcd_fill(uint16_t color)
{
    ESP_LOGD(TAG, "全屏填充颜色 0x%04X", color);
    
    /* 设置全屏地址窗口 */
    lcd_set_addr(0, 0, lcd_width - 1, lcd_height - 1);
    
    /* 设置为数据模式 */
    gpio_set_level(LCD_DC_PIN, LCD_DATA);
    gpio_set_level(LCD_CS_PIN, 0);
    
    /* 构建一行数据缓冲区 */
    uint16_t line_buf[LCD_WIDTH];
    for (uint16_t i = 0; i < LCD_WIDTH; i++) {
        line_buf[i] = color;
    }
    
    /* 配置 SPI 事务 */
    spi_transaction_t t = {
        .length = LCD_WIDTH * 16,
        .tx_buffer = line_buf,
    };
    
    /* 逐行发送数据 */
    for (uint16_t y = 0; y < LCD_HEIGHT; y++) {
        spi_device_transmit(lcd_spi_handle, &t);
    }
    
    /* 拉高 CS 片选 */
    gpio_set_level(LCD_CS_PIN, 1);
    
    ESP_LOGD(TAG, "填充完成, %d 像素", (uint32_t)lcd_width * lcd_height);
}

/**
 * @brief 在指定坐标绘制一个像素点
 * 
 * @param x X 坐标
 * @param y Y 坐标
 * @param color 颜色（RGB565）
 */
void lcd_draw_point(uint16_t x, uint16_t y, uint16_t color)
{
    /* 坐标合法性校验 */
    if (x >= lcd_width || y >= lcd_height) {
        ESP_LOGW(TAG, "像素坐标越界: (%d, %d), 屏幕尺寸: %dx%d", x, y, lcd_width, lcd_height);
        return;
    }
    
    /* 设置单点地址窗口 */
    lcd_set_addr(x, y, x, y);
    
    /* 写入颜色数据 */
    lcd_write_data16(color);
}

/* SPI 单次最大传输字节数 */
#define SPI_MAX_TRANSFER 2048

/**
 * @brief 在指定区域绘制像素数据
 * 
 * 将 RGB565 像素数据绘制到指定矩形区域
 * 
 * @param x0 起始 X 坐标
 * @param y0 起始 Y 坐标
 * @param x1 结束 X 坐标
 * @param y1 结束 Y 坐标
 * @param data RGB565 像素数据指针
 */
void lcd_draw_area(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint16_t *data)
{
    /* 坐标合法性校验 */
    if (x0 >= lcd_width || y0 >= lcd_height || x1 >= lcd_width || y1 >= lcd_height) {
        ESP_LOGW(TAG, "区域坐标越界: (%d,%d)-(%d,%d), 屏幕尺寸: %dx%d", x0, y0, x1, y1, lcd_width, lcd_height);
        return;
    }
    
    /* 坐标顺序校验 */
    if (x0 > x1 || y0 > y1) {
        ESP_LOGW(TAG, "无效区域: x0=%d > x1=%d 或 y0=%d > y1=%d", x0, x1, y0, y1);
        return;
    }
    
    /* 数据指针校验 */
    if (data == NULL) {
        ESP_LOGW(TAG, "绘制数据指针为 NULL");
        return;
    }
    
    /* 设置地址窗口 */
    lcd_set_addr(x0, y0, x1, y1);
    
    /* 设置为数据模式 */
    gpio_set_level(LCD_DC_PIN, LCD_DATA);
    gpio_set_level(LCD_CS_PIN, 0);
    
    /* 计算总像素数和总字节数 */
    uint32_t total = (uint32_t)(x1 - x0 + 1) * (y1 - y0 + 1);
    uint32_t bytes = total * 2;
    uint32_t offset = 0;
    
    ESP_LOGD(TAG, "绘制区域: (%d,%d)-(%d,%d), %d 像素, %d 字节", x0, y0, x1, y1, total, bytes);
    
    /* 分批发送数据（避免超出 SPI 传输限制） */
    while (offset < bytes) {
        uint32_t chunk = bytes - offset;
        if (chunk > SPI_MAX_TRANSFER) {
            chunk = SPI_MAX_TRANSFER;
        }
        
        /* 配置 SPI 事务 */
        spi_transaction_t t = {
            .length = chunk * 8,
            .tx_buffer = (uint8_t*)data + offset,
        };
        
        /* 执行 SPI 传输 */
        spi_device_transmit(lcd_spi_handle, &t);
        offset += chunk;
    }
    
    /* 拉高 CS 片选 */
    gpio_set_level(LCD_CS_PIN, 1);
    
    ESP_LOGD(TAG, "区域绘制完成");
}

/**
 * @brief 设置屏幕显示方向
 * 
 * @param dir 旋转角度（0-3）
 */
void lcd_set_dir(uint8_t dir)
{
    lcd_rotation = dir % 4;
    
    uint8_t madctl = 0;
    
    switch (lcd_rotation) {
        case 0:
            madctl = 0xC0;
            lcd_width = LCD_WIDTH;
            lcd_height = LCD_HEIGHT;
            break;
        case 1:
            madctl = 0x60;
            lcd_width = LCD_HEIGHT;
            lcd_height = LCD_WIDTH;
            break;
        case 2:
            madctl = 0x00;
            lcd_width = LCD_WIDTH;
            lcd_height = LCD_HEIGHT;
            break;
        case 3:
            madctl = 0xA0;
            lcd_width = LCD_HEIGHT;
            lcd_height = LCD_WIDTH;
            break;
        default:
            break;
    }
    
    /* 写入 MADCTL 寄存器 */
    lcd_write_cmd(0x36);
    lcd_write_data(madctl);
    
    ESP_LOGI(TAG, "LCD 旋转设置为 %d, MADCTL=0x%02X, 尺寸=%dx%d", dir, madctl, lcd_width, lcd_height);
}

/* 包含字库头文件 */
#include "font_8x16.h"

/**
 * @brief 在指定坐标绘制单个字符
 * 
 * 使用 8x16 点阵字库绘制 ASCII 字符
 * 
 * @param x X 坐标
 * @param y Y 坐标
 * @param ch 要绘制的字符
 * @param color 前景色（RGB565）
 * @param bg_color 背景色（RGB565）
 */
void lcd_draw_char(uint16_t x, uint16_t y, char ch, uint16_t color, uint16_t bg_color)
{
    /* 坐标合法性校验 */
    if (x >= lcd_width || y >= lcd_height) {
        ESP_LOGW(TAG, "字符坐标越界: (%d, %d), 屏幕尺寸: %dx%d", x, y, lcd_width, lcd_height);
        return;
    }
    
    /* 字符边界校验 */
    if (x + FONT_WIDTH > lcd_width || y + FONT_HEIGHT > lcd_height) {
        ESP_LOGW(TAG, "字符超出屏幕边界: (%d, %d), 字符尺寸: %dx%d", x, y, FONT_WIDTH, FONT_HEIGHT);
        return;
    }
    
    /* 字库范围校验 */
    if (ch < FONT_START || ch > FONT_END) {
        ESP_LOGW(TAG, "字符不在字库范围内: '%c' (0x%02X), 字库范围: 0x%02X-0x%02X", 
                 ch, (unsigned char)ch, FONT_START, FONT_END);
        return;
    }
    
    /* 计算字符在字库中的索引 */
    uint16_t char_index = (uint16_t)(ch - FONT_START);
    ESP_LOGD(TAG, "绘制字符 '%c' (0x%02X), 索引=%d, 位置=(%d, %d), 颜色=0x%04X, 背景=0x%04X", 
             ch, (unsigned char)ch, char_index, x, y, color, bg_color);
    
    /* 获取字库数据 */
    const uint8_t *font = font_8x16[char_index];
    
    /* 构建像素缓冲区 */
    uint16_t buf[FONT_WIDTH * FONT_HEIGHT];
    uint16_t *buf_ptr = buf;
    
    /* 逐行逐列转换字模数据为像素颜色 */
    for (int row = 0; row < FONT_HEIGHT; row++) {
        uint8_t byte = font[row];
        for (int col = 0; col < FONT_WIDTH; col++) {
            if (byte & (0x80 >> col)) {
                *buf_ptr = color;
            } else {
                *buf_ptr = bg_color;
            }
            buf_ptr++;
        }
    }
    
    /* 调用区域绘制函数 */
    lcd_draw_area(x, y, x + FONT_WIDTH - 1, y + FONT_HEIGHT - 1, buf);
}

/**
 * @brief 在指定坐标绘制字符串
 * 
 * 自动处理换行和边界检查
 * 
 * @param x X 坐标
 * @param y Y 坐标
 * @param str 要绘制的字符串
 * @param color 前景色（RGB565）
 * @param bg_color 背景色（RGB565）
 */
void lcd_draw_string(uint16_t x, uint16_t y, const char *str, uint16_t color, uint16_t bg_color)
{
    /* 字符串指针校验 */
    if (str == NULL) {
        ESP_LOGW(TAG, "字符串指针为 NULL");
        return;
    }
    
    /* 起始坐标校验 */
    if (x >= lcd_width || y >= lcd_height) {
        ESP_LOGW(TAG, "字符串起始坐标越界: (%d, %d), 屏幕尺寸: %dx%d", x, y, lcd_width, lcd_height);
        return;
    }
    
    uint16_t current_x = x;
    uint16_t current_y = y;
    
    ESP_LOGI(TAG, "绘制字符串 '%s' 位置=(%d, %d), 颜色=0x%04X, 背景=0x%04X", 
             str, current_x, current_y, color, bg_color);
    
    /* 逐字符绘制 */
    while (*str) {
        /* 处理换行符 */
        if (*str == '\n') {
            current_x = 0;
            current_y += FONT_HEIGHT;
            str++;
            continue;
        }
        
        /* 自动换行 */
        if (current_x + FONT_WIDTH > lcd_width) {
            current_x = 0;
            current_y += FONT_HEIGHT;
        }
        
        /* 垂直边界检查 */
        if (current_y + FONT_HEIGHT > lcd_height) {
            ESP_LOGW(TAG, "字符串超出屏幕高度, 字符: '%c'", *str);
            break;
        }
        
        /* 绘制单个字符 */
        lcd_draw_char(current_x, current_y, *str, color, bg_color);
        
        /* 移动到下一个字符位置 */
        current_x += FONT_WIDTH;
        str++;
    }
    
    ESP_LOGI(TAG, "字符串绘制完成");
}

/**
 * @brief LCD 测试显示函数
 * 
 * 在黑底上绘制三行测试文字，用于验证驱动是否正常工作
 * 可在上电初始化后调用
 */
void lcd_test_display(void)
{
    ESP_LOGI(TAG, "运行 LCD 测试显示");
    
    /* 填充黑色背景 */
    lcd_fill(COLOR_BLACK);
    ESP_LOGI(TAG, "测试: 黑色背景填充完成");
    
    /* 计算三行文字的位置 */
    uint16_t line1_y = (LCD_HEIGHT - 48) / 2;
    uint16_t line2_y = line1_y + 16;
    uint16_t line3_y = line2_y + 16;
    
    uint16_t line1_x = (LCD_WIDTH - strlen("LCD TEST OK") * 8) / 2;
    uint16_t line2_x = (LCD_WIDTH - strlen("AI Watch") * 8) / 2;
    uint16_t line3_x = (LCD_WIDTH - strlen("1234567890") * 8) / 2;
    
    /* 绘制第一行白色文字 */
    ESP_LOGI(TAG, "测试: 绘制第一行文字位置=(%d, %d)", line1_x, line1_y);
    lcd_draw_string(line1_x, line1_y, "LCD TEST OK", COLOR_WHITE, COLOR_BLACK);
    
    /* 绘制第二行红色文字 */
    ESP_LOGI(TAG, "测试: 绘制第二行文字位置=(%d, %d)", line2_x, line2_y);
    lcd_draw_string(line2_x, line2_y, "AI Watch", COLOR_RED, COLOR_BLACK);
    
    /* 绘制第三行绿色文字 */
    ESP_LOGI(TAG, "测试: 绘制第三行文字位置=(%d, %d)", line3_x, line3_y);
    lcd_draw_string(line3_x, line3_y, "1234567890", COLOR_GREEN, COLOR_BLACK);
    
    ESP_LOGI(TAG, "LCD 测试显示完成");
}
