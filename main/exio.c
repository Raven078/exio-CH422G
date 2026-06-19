/**
 * Проект exio: мигание подсветкой через CH422G (новый I2C API ESP-IDF 6.1).
 * Плата: Waveshare ESP32-S3-Touch-LCD-7 Rev1.2.
 * Особенности:
 *   - Адрес CH422G: 0x24 (не 0x20, согласно обнаруженному поведению)
 *   - Подсветка: EXIO0 (IO0), активный LOW (LOW = ON, HIGH = OFF)
 *   - TP_RST: EXIO1 (IO1), безопасный HIGH
 *   - SD_CS:  EXIO4 (IO4), безопасный HIGH
 *   - USB_SEL: EXIO5 (IO5), LOW = USB, HIGH = CAN
 *   - Остальные выходы не задействованы -> оставлены в HIGH
 * I2C: SDA=GPIO8, SCL=GPIO9.
 */

#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_check.h"

static const char *TAG = "exio";

// ---------- Параметры I2C ----------
#define I2C_MASTER_SCL_IO          9
#define I2C_MASTER_SDA_IO          8
#define I2C_MASTER_FREQ_HZ         50000
#define I2C_MASTER_NUM             I2C_NUM_0

// Адрес CH422G (для Rev1.2 = 0x24)
#define CH422G_ADDR                0x24

// Номер выхода для подсветки (EXIO0)
#define BACKLIGHT_IO               0

// ---------- Глобальные дескрипторы ----------
static i2c_master_bus_handle_t bus_handle;
static i2c_master_dev_handle_t dev_handle;

/**
 * @brief Инициализация I2C и проверка CH422G.
 */
static esp_err_t i2c_init(void)
{
    i2c_master_bus_config_t bus_config = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = I2C_MASTER_NUM,
        .scl_io_num = I2C_MASTER_SCL_IO,
        .sda_io_num = I2C_MASTER_SDA_IO,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = false,
    };
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_config, &bus_handle), TAG, "Ошибка шины I2C");

    i2c_device_config_t dev_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = CH422G_ADDR,
        .scl_speed_hz = I2C_MASTER_FREQ_HZ,
    };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus_handle, &dev_config, &dev_handle), TAG, "Ошибка добавления устройства");

    esp_err_t err = i2c_master_probe(bus_handle, CH422G_ADDR, pdMS_TO_TICKS(200));
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "CH422G не отвечает на адресе 0x%02X", CH422G_ADDR);
        return err;
    }
    ESP_LOGI(TAG, "CH422G обнаружен на адресе 0x%02X", CH422G_ADDR);
    return ESP_OK;
}

/**
 * @brief Отправить байт в CH422G.
 */
static esp_err_t ch422g_write(uint8_t data)
{
    uint8_t buf[1] = { data };
    return i2c_master_transmit(dev_handle, buf, sizeof(buf), pdMS_TO_TICKS(100));
}

/**
 * @brief Установить уровень на одном выходе (IO0..IO7).
 * @param io Номер выхода (0-7).
 * @param high true = HIGH, false = LOW.
 */
static esp_err_t ch422g_set_io(int io, bool high)
{
    if (io < 0 || io > 7) return ESP_ERR_INVALID_ARG;

    static uint8_t current = 0xFF;  // изначально все HIGH
    if (high) {
        current |= (1 << io);
    } else {
        current &= ~(1 << io);
    }
    return ch422g_write(current);
}

void app_main(void)
{
    esp_err_t ret = i2c_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Ошибка инициализации: 0x%x", ret);
        vTaskDelay(pdMS_TO_TICKS(5000));
        esp_restart();
    }

    // Начальное безопасное состояние:
    // IO0 (подсветка) = HIGH (выключена, чтобы не мешать старту)
    // IO1 (TP_RST)     = HIGH
    // IO4 (SD_CS)      = HIGH
    // IO5 (USB_SEL)    = LOW  (USB mode)
    // Остальные = HIGH
    uint8_t init_state = 0xFF & ~(1 << 5);   // сброшен бит 5 -> LOW, все остальные 1
    ESP_ERROR_CHECK(ch422g_write(init_state));
    ESP_LOGI(TAG, "Начальное состояние: 0x%02X (подсветка выкл, TP_RST=H, SD_CS=H, USB=L)", init_state);
    vTaskDelay(pdMS_TO_TICKS(1000));

    while (1) {
        // Включить подсветку (LOW)
        ESP_LOGI(TAG, "Подсветка ON (IO%d=LOW)", BACKLIGHT_IO);
        ESP_ERROR_CHECK(ch422g_set_io(BACKLIGHT_IO, false));
        vTaskDelay(pdMS_TO_TICKS(1000));

        // Выключить подсветку (HIGH)
        ESP_LOGI(TAG, "Подсветка OFF (IO%d=HIGH)", BACKLIGHT_IO);
        ESP_ERROR_CHECK(ch422g_set_io(BACKLIGHT_IO, true));
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}