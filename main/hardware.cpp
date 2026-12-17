#include "hardware.h"
#include "komoot_profile.h"

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <sys/time.h>

#include "driver/gpio.h"
#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "driver/uart.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_netif.h"
#include "esp_rom_gpio.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "soc/gpio_sig_map.h"

namespace {
i2c_master_bus_handle_t bus = nullptr;
i2c_master_dev_handle_t expander = nullptr, gauge = nullptr, charger = nullptr, rtc = nullptr;
portMUX_TYPE status_lock = portMUX_INITIALIZER_UNLOCKED;
KoRoFoStatus status = {false, 0, 0, 0, -1, false, false, false, -127, 0, 0, false};
int64_t last_gps_us = 0;
bool wifi_started = false;
volatile bool wifi_has_ip = false;

i2c_master_dev_handle_t add_device(unsigned address)
{
    if (!bus || i2c_master_probe(bus, address, 50) != ESP_OK) return nullptr;
    i2c_device_config_t config = {};
    config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    config.device_address = address;
    config.scl_speed_hz = 100000;
    i2c_master_dev_handle_t device = nullptr;
    return i2c_master_bus_add_device(bus, &config, &device) == ESP_OK ? device : nullptr;
}

bool read_reg(i2c_master_dev_handle_t device, uint8_t reg, uint8_t *data, size_t size)
{
    return device && i2c_master_transmit_receive(device, &reg, 1, data, size, 50) == ESP_OK;
}

bool write_reg(i2c_master_dev_handle_t device, uint8_t reg, uint8_t value)
{
    const uint8_t bytes[] = {reg, value};
    return device && i2c_master_transmit(device, bytes, sizeof(bytes), 50) == ESP_OK;
}

int bcd(uint8_t value) { return (value >> 4) * 10 + (value & 15); }

void set_utc(int year, int month, int day, int hour, int minute, int second)
{
    if (year < 2024 || year > 2099 || month < 1 || month > 12 || day < 1 || day > 31 ||
        hour > 23 || minute > 59 || second > 60) return;
    auto leap = [](int y) { return y % 4 == 0 && (y % 100 != 0 || y % 400 == 0); };
    const int month_days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int64_t days = 0;
    for (int y = 1970; y < year; y++) days += leap(y) ? 366 : 365;
    for (int m = 1; m < month; m++) days += month_days[m-1] + (m == 2 && leap(year) ? 1 : 0);
    days += day - 1;
    const time_t timestamp = static_cast<time_t>(days * 86400 + hour * 3600 + minute * 60 + second);
    if (timestamp > 1704067200) {
        timeval tv = {timestamp, 0};
        settimeofday(&tv, nullptr);
    }
}

double nmea_coordinate(const char *text, const char *hemisphere)
{
    if (!text || !*text || !hemisphere || !*hemisphere) return NAN;
    const double raw = strtod(text, nullptr);
    const int degrees = static_cast<int>(raw / 100);
    double result = degrees + (raw - degrees * 100) / 60;
    if (*hemisphere == 'S' || *hemisphere == 'W') result = -result;
    return result;
}

void parse_nmea(char *line)
{
    char *star = strchr(line, '*');
    if (!star || line[0] != '$' || strlen(star) < 3) return;
    unsigned checksum = 0;
    for (char *p = line + 1; p < star; p++) checksum ^= static_cast<unsigned char>(*p);
    if (checksum != strtoul(star + 1, nullptr, 16)) return;
    *star = 0;
    char *fields[24] = {line};
    size_t count = 1;
    for (char *p = line; *p && count < 24; p++) {
        if (*p == ',') { *p = 0; fields[count++] = p + 1; }
    }
    if (strlen(fields[0]) < 6) return;
    const char *type = fields[0] + strlen(fields[0]) - 3;
    if (strcmp(type, "GGA") == 0 && count > 7) {
        const int quality = atoi(fields[6]);
        const int satellites = atoi(fields[7]);
        const double lat = nmea_coordinate(fields[2], fields[3]);
        const double lng = nmea_coordinate(fields[4], fields[5]);
        const bool valid = quality > 0 && std::isfinite(lat) && std::isfinite(lng) &&
                           fabs(lat) <= 90 && fabs(lng) <= 180;
        char *elevation_end = nullptr;
        float elevation = count > 10 ? strtof(fields[9], &elevation_end) : 0;
        bool has_elevation = count > 10 && elevation_end != fields[9] && !*elevation_end &&
            strcmp(fields[10], "M") == 0 && std::isfinite(elevation) && fabs(elevation) < 12000;
        portENTER_CRITICAL(&status_lock);
        status.gps_fix = valid;
        status.satellites = satellites;
        last_gps_us = esp_timer_get_time();
        if (valid) {
            status.latitude = lat; status.longitude = lng;
            status.gps_elevation = elevation; status.gps_has_elevation = has_elevation;
        }
        portEXIT_CRITICAL(&status_lock);
    } else if (strcmp(type, "RMC") == 0 && count > 9 && fields[2][0] == 'A' &&
               strlen(fields[1]) >= 6 && strlen(fields[9]) == 6 && time(nullptr) < 1704067200) {
        const char *t = fields[1], *d = fields[9];
        set_utc(2000 + (d[4]-'0')*10 + d[5]-'0', (d[2]-'0')*10 + d[3]-'0',
                (d[0]-'0')*10 + d[1]-'0', (t[0]-'0')*10 + t[1]-'0',
                (t[2]-'0')*10 + t[3]-'0', (t[4]-'0')*10 + t[5]-'0');
    }
}

void gps_task(void *)
{
    char line[160];
    size_t length = 0;
    uint8_t byte;
    while (true) {
        if (uart_read_bytes(UART_NUM_1, &byte, 1, pdMS_TO_TICKS(100)) != 1) continue;
        if (byte == '$') { line[0] = '$'; length = 1; }
        else if (length && byte == '\n') {
            if (line[length-1] == '\r') length--;
            line[length] = 0;
            parse_nmea(line);
            length = 0;
        } else if (length && length < sizeof(line)-1) line[length++] = byte;
        else length = 0;
    }
}

void wifi_event(void *, esp_event_base_t base, int32_t id, void *)
{
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        wifi_has_ip = true;
        puts("KoRoFo Wi-Fi connected.");
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_has_ip = false;
        puts("KoRoFo Wi-Fi disconnected.");
    }
}

void wifi_reconnect_task(void *)
{
    while (true) {
        if (!wifi_has_ip) esp_wifi_connect();
        vTaskDelay(pdMS_TO_TICKS(15000));
    }
}

void trim(char *value)
{
    size_t n = strlen(value);
    while (n && (value[n-1] == '\r' || value[n-1] == '\n' || value[n-1] == ' ' || value[n-1] == '\t')) value[--n] = 0;
    size_t start = 0;
    while (value[start] == ' ' || value[start] == '\t') start++;
    if (start) memmove(value, value + start, strlen(value + start) + 1);
    n = strlen(value);
    if (n >= 2 && value[0] == '"' && value[n-1] == '"') {
        memmove(value, value + 1, n - 2); value[n-2] = 0;
    }
}
}

bool hardware_init_bus()
{
    i2c_master_bus_config_t config = {};
    config.i2c_port = I2C_NUM_0;
    config.sda_io_num = GPIO_NUM_39;
    config.scl_io_num = GPIO_NUM_40;
    config.clk_source = I2C_CLK_SRC_DEFAULT;
    config.glitch_ignore_cnt = 7;
    config.flags.enable_internal_pullup = true;
    if (i2c_new_master_bus(&config, &bus) != ESP_OK) return false;
    expander = add_device(0x20);
    gauge = add_device(0x55);
    charger = add_device(0x6B);
    rtc = add_device(0x51);
    return expander != nullptr;
}

i2c_master_bus_handle_t korofo_i2c_bus() { return bus; }

bool hardware_function_pressed(bool &pressed)
{
    // The H752-01 IO48 button is active-low on PCA9535 port 1, bit 2.
    uint8_t input;
    if (!read_reg(expander, 0x01, &input, 1)) return false;
    pressed = !(input & (1 << 2));
    return true;
}

bool hardware_mount_card()
{
    gpio_set_level(GPIO_NUM_12, 1);
    gpio_set_level(GPIO_NUM_46, 1);
    gpio_set_direction(GPIO_NUM_12, GPIO_MODE_OUTPUT);
    gpio_set_direction(GPIO_NUM_46, GPIO_MODE_OUTPUT);
    spi_bus_config_t config = {};
    config.mosi_io_num = GPIO_NUM_13; config.miso_io_num = GPIO_NUM_21;
    config.sclk_io_num = GPIO_NUM_14; config.quadwp_io_num = -1; config.quadhd_io_num = -1;
    config.max_transfer_sz = 4096;
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    if (spi_bus_initialize(static_cast<spi_host_device_t>(host.slot), &config, SDSPI_DEFAULT_DMA) != ESP_OK) return false;
    // Keep an internal DMA buffer available for FatFs even while TLS uses RAM.
    // FatFs serializes access to this volume, so the buffer can be shared.
    constexpr size_t dma_bytes = 4096;
    void *dma_buffer = heap_caps_malloc(dma_bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!dma_buffer) {
        puts("KoRoFo TF mount: could not reserve DMA buffer.");
        spi_bus_free(static_cast<spi_host_device_t>(host.slot));
        return false;
    }
    host.dma_aligned_buffer = dma_buffer;
    host.unaligned_multi_block_rw_max_chunk_size = dma_bytes / 512;
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.host_id = static_cast<spi_host_device_t>(host.slot);
    slot.gpio_cs = GPIO_NUM_12;
    esp_vfs_fat_mount_config_t mount = {};
    mount.format_if_mount_failed = false;
    mount.max_files = 8;
    sdmmc_card_t *card = nullptr;
    const esp_err_t error = esp_vfs_fat_sdspi_mount("/sdcard", &host, &slot, &mount, &card);
    if (error != ESP_OK) {
        printf("KoRoFo TF mount failed: %s\n", esp_err_to_name(error));
        heap_caps_free(dma_buffer);
        spi_bus_free(static_cast<spi_host_device_t>(host.slot));
        return false;
    }
    // The card retains dma_buffer for the lifetime of the mounted volume.
    puts("KoRoFo TF card mounted with reserved DMA buffer.");
    return true;
}

bool hardware_read_settings(KoRoFoSettings &settings)
{
    settings = {};
    snprintf(settings.komoot_sport, sizeof(settings.komoot_sport), "%s", "mtb");
    snprintf(settings.komoot_activity_name, sizeof(settings.komoot_activity_name), "%s", "MTB Ride");
    snprintf(settings.komoot_visibility, sizeof(settings.komoot_visibility), "%s", "public");
    snprintf(settings.timezone, sizeof(settings.timezone), "%s", "CET-1CEST,M3.5.0,M10.5.0/3");
    FILE *file = fopen("/sdcard/SETTINGS.INI", "r");
    if (!file) return false;
    char line[400];
    while (fgets(line, sizeof(line), file)) {
        char *value = strchr(line, '=');
        if (!value) continue;
        *value++ = 0; trim(line); trim(value);
        if (strcmp(line, "WIFI_NETWORK") == 0) snprintf(settings.ssid, sizeof(settings.ssid), "%s", value);
        else if (strcmp(line, "WIFI_PASSWORD") == 0) snprintf(settings.password, sizeof(settings.password), "%s", value);
        else if (strcmp(line, "OFFLINEMAPS_URL") == 0) snprintf(settings.maps_url, sizeof(settings.maps_url), "%s", value);
        else if (strcmp(line, "KOMOOT_LOGIN") == 0) snprintf(settings.komoot_login, sizeof(settings.komoot_login), "%s", value);
        else if (strcmp(line, "KOMOOT_PASSWORD") == 0) snprintf(settings.komoot_password, sizeof(settings.komoot_password), "%s", value);
        else if (strcmp(line, "KOMOOT_ACTIVITY_NAME") == 0) {
            if (komoot_activity_name_valid(value)) snprintf(settings.komoot_activity_name, sizeof(settings.komoot_activity_name), "%s", value);
            else puts("KoRoFo: invalid KOMOOT_ACTIVITY_NAME; keeping default.");
        }
        else if (strcmp(line, "KOMOOT_SPORT") == 0) {
            if (komoot_sport_valid(value)) snprintf(settings.komoot_sport, sizeof(settings.komoot_sport), "%s", value);
            else { snprintf(settings.komoot_sport, sizeof(settings.komoot_sport), "%s", "mtb"); puts("KoRoFo: invalid KOMOOT_SPORT; using mtb."); }
        } else if (strcmp(line, "KOMOOT_VISIBILITY") == 0) {
            if (komoot_visibility_valid(value)) snprintf(settings.komoot_visibility, sizeof(settings.komoot_visibility), "%s", value);
            else { snprintf(settings.komoot_visibility, sizeof(settings.komoot_visibility), "%s", "private"); puts("KoRoFo: invalid KOMOOT_VISIBILITY; using private."); }
        }
        else if (strcmp(line, "TZ") == 0 && *value) snprintf(settings.timezone, sizeof(settings.timezone), "%s", value);
    }
    fclose(file);
    return settings.ssid[0] && strncmp(settings.maps_url, "https://", 8) == 0;
}

void hardware_set_clock_from_rtc()
{
    uint8_t time[7];
    if (!read_reg(rtc, 0x02, time, sizeof(time)) || (time[0] & 0x80)) return;
    set_utc(2000 + bcd(time[6]), bcd(time[5] & 0x1f), bcd(time[3] & 0x3f),
            bcd(time[2] & 0x3f), bcd(time[1] & 0x7f), bcd(time[0] & 0x7f));
}

bool hardware_start_gps()
{
    uint8_t direction, output;
    if (!read_reg(expander, 0x06, &direction, 1) || !read_reg(expander, 0x02, &output, 1) ||
        !write_reg(expander, 0x02, output | 1) || !write_reg(expander, 0x06, direction & ~1)) return false;
    uart_config_t config = {};
    config.baud_rate = 38400; config.data_bits = UART_DATA_8_BITS;
    config.parity = UART_PARITY_DISABLE; config.stop_bits = UART_STOP_BITS_1;
    config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE; config.source_clk = UART_SCLK_DEFAULT;
    gpio_reset_pin(GPIO_NUM_44);
    esp_rom_gpio_connect_in_signal(GPIO_MATRIX_CONST_ONE_INPUT, U0RXD_IN_IDX, false);
    if (uart_driver_install(UART_NUM_1, 1024, 0, 0, nullptr, 0) != ESP_OK ||
        uart_param_config(UART_NUM_1, &config) != ESP_OK ||
        uart_set_pin(UART_NUM_1, 43, 44, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) != ESP_OK) return false;
    return xTaskCreate(gps_task, "korofo_gps", 4096, nullptr, 4, nullptr) == pdPASS;
}

void hardware_start_wifi(const KoRoFoSettings &settings)
{
    if (!settings.ssid[0]) return;
    if (nvs_flash_init() != ESP_OK || esp_netif_init() != ESP_OK ||
        esp_event_loop_create_default() != ESP_OK || !esp_netif_create_default_wifi_sta()) {
        puts("KoRoFo network initialization failed."); return;
    }
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    if (esp_wifi_init(&init) != ESP_OK) { puts("KoRoFo Wi-Fi initialization failed."); return; }
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event, nullptr);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, nullptr);
    wifi_config_t config = {};
    memcpy(config.sta.ssid, settings.ssid, strlen(settings.ssid));
    memcpy(config.sta.password, settings.password, strlen(settings.password));
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (esp_wifi_set_mode(WIFI_MODE_STA) != ESP_OK || esp_wifi_set_config(WIFI_IF_STA, &config) != ESP_OK ||
        esp_wifi_start() != ESP_OK) { puts("KoRoFo Wi-Fi start failed."); return; }
    memset(&config, 0, sizeof(config));
    wifi_started = true;
    xTaskCreate(wifi_reconnect_task, "korofo_wifi", 3072, nullptr, 3, nullptr);
}

KoRoFoStatus hardware_status()
{
    KoRoFoStatus result;
    portENTER_CRITICAL(&status_lock);
    result = status;
    const int64_t last_fix = last_gps_us;
    portEXIT_CRITICAL(&status_lock);
    if (!last_fix || esp_timer_get_time() - last_fix > 10000000) result.gps_fix = false;
    result.gps_fix_us = last_fix;
    uint8_t bytes[2], value;
    if (read_reg(gauge, 0x2c, bytes, 2)) {
        int percent = bytes[0] | (bytes[1] << 8);
        result.battery_percent = percent <= 100 ? percent : -1;
    }
    if (read_reg(charger, 0x0b, &value, 1)) result.charging = ((value >> 3) & 3) == 1 || ((value >> 3) & 3) == 2;
    if (read_reg(charger, 0x11, &value, 1)) result.usb_connected = (value & 0xe0) != 0;
    result.wifi_connected = wifi_has_ip;
    wifi_ap_record_t ap = {};
    if (wifi_started && wifi_has_ip && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) result.wifi_rssi = ap.rssi;
    return result;
}
