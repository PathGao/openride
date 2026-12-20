#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "light_check.h"

static const char *TAG = "s31";
static i2c_master_bus_handle_t bus;
static i2c_master_dev_handle_t expander, leds;
enum { TIMEOUT_MS = 50 };

static bool probe(uint8_t addr)
{
    esp_err_t e = i2c_master_probe(bus, addr, TIMEOUT_MS);
    ESP_LOGI(TAG, "probe 0x%02x: %s", addr, esp_err_to_name(e));
    return e == ESP_OK;
}

static bool read_reg(uint8_t reg, uint8_t *value)
{
    return i2c_master_transmit_receive(expander, &reg, 1, value, 1, TIMEOUT_MS) == ESP_OK;
}

static bool write_reg(uint8_t addr, uint8_t reg, uint8_t value)
{
    const uint8_t data[] = {reg, value};
    return i2c_master_transmit(addr == TCA9535 ? expander : leds, data, sizeof data, TIMEOUT_MS) == ESP_OK;
}

static void delay_ms(unsigned ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms) + 1);
}

void app_main(void)
{
    const i2c_master_bus_config_t cfg = {
        .i2c_port = I2C_NUM_0, .sda_io_num = GPIO_NUM_0, .scl_io_num = GPIO_NUM_1,
        .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&cfg, &bus));
    i2c_device_config_t device = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = TCA9535, .scl_speed_hz = 100000,
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &device, &expander));
    device.device_address = IS31FL3236A;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &device, &leds));

    const check_io_t io = {probe, read_reg, write_reg, delay_ms};
#ifdef CONFIG_OPENRIDE_LED_TEST
    check_result_t result = light_check(&io, true);
    if (result == TEST_OK) ESP_LOGI(TAG, "LED sequence sent; verify 12 RGB positions from left to right, then off");
    else if (result == SHUTDOWN_FAILED) ESP_LOGE(TAG, "SDB shutdown failed; disconnect power");
    else ESP_LOGE(TAG, "LED test failed");
#else
    light_check(&io, false);
    ESP_LOGI(TAG, "Probe only; SDB low may prevent 0x%02x from responding", IS31FL3236A);
#endif
    ESP_ERROR_CHECK(i2c_master_bus_rm_device(leds));
    ESP_ERROR_CHECK(i2c_master_bus_rm_device(expander));
    ESP_ERROR_CHECK(i2c_del_master_bus(bus));
}
