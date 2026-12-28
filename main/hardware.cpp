#include "hardware.h"
#include "komoot_profile.h"
#include "gps_probe.h"
#include "gps_course.h"
#include "clock_sync.h"
#include "wifi_policy.h"
#include "power_poll.h"

#include <cerrno>
#include <atomic>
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
#include "esp_netif_sntp.h"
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
KoRoFoStatus status = {false, 0, 0, 0, -1, false, false, 0, 0, false, false, 0};
int64_t last_gps_us = 0;
int64_t last_course_us = 0;
std::atomic<bool> wifi_has_ip{false};
std::atomic<bool> wifi_backing_off{false}, wifi_retry_requested{false};
TaskHandle_t wifi_worker = nullptr;
bool network_time_started = false;
std::atomic_flag rtc_write_busy = ATOMIC_FLAG_INIT;
int64_t last_rtc_sync = 0;
int64_t last_rtc_sync_us = 0;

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

void save_external_time_to_rtc(time_t timestamp)
{
    uint8_t registers[7], control;
    if (!rtc || !clock_rtc_registers(timestamp, registers) || rtc_write_busy.test_and_set()) return;
    // Avoid writing on every GPS sentence. Retry on failure and refresh periodically.
    int64_t now_us = esp_timer_get_time();
    int64_t elapsed = (now_us - last_rtc_sync_us) / 1000000;
    if (last_rtc_sync && elapsed < 21600 &&
        std::llabs(timestamp - last_rtc_sync - elapsed) <= 2) {
        rtc_write_busy.clear();
        return;
    }
    bool ok = read_reg(rtc, 0x00, &control, 1);
    if (ok) {
        ok = write_reg(rtc, 0x00, control | 0x20);
        if (ok) {
            uint8_t bytes[8] = {0x02};
            memcpy(bytes + 1, registers, sizeof(registers));
            ok = i2c_master_transmit(rtc, bytes, sizeof(bytes), 50) == ESP_OK;
            // Restart the oscillator even if the register write failed.
            bool restarted = write_reg(rtc, 0x00, control & ~0x20);
            ok = ok && restarted;
        }
    }
    if (ok) {
        last_rtc_sync = timestamp;
        last_rtc_sync_us = now_us;
        puts("KoRoFo RTC updated from external time.");
    } else puts("KoRoFo could not update RTC; will retry on the next time sync.");
    rtc_write_busy.clear();
}

void save_network_time_task(void *)
{
    save_external_time_to_rtc(time(nullptr));
    vTaskDelete(nullptr);
}

void set_utc(int year, int month, int day, int hour, int minute, int second, const char *source)
{
    const time_t timestamp = static_cast<time_t>(clock_utc_seconds(year, month, day, hour, minute, second));
    if (clock_needs_update(time(nullptr), timestamp)) {
        timeval tv = {timestamp, 0};
        settimeofday(&tv, nullptr);
        printf("KoRoFo clock synchronized from %s.\n", source);
    }
    if (strcmp(source, "GPS") == 0 && timestamp > 1704067200) save_external_time_to_rtc(timestamp);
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

bool parse_nmea(char *line)
{
    char *star = strchr(line, '*');
    if (!gps_nmea_checksum_valid(line)) return false;
    *star = 0;
    char *fields[24] = {line};
    size_t count = 1;
    for (char *p = line; *p && count < 24; p++) {
        if (*p == ',') { *p = 0; fields[count++] = p + 1; }
    }
    if (strlen(fields[0]) < 6) return false;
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
    } else if (strcmp(type, "RMC") == 0 && count > 9) {
        double course = 0;
        bool has_course = gps_course_from_rmc(fields[2][0] == 'A', fields[7], fields[8], course);
        portENTER_CRITICAL(&status_lock);
        status.gps_has_course = has_course;
        status.gps_course_degrees = course;
        last_course_us = has_course ? esp_timer_get_time() : 0;
        portEXIT_CRITICAL(&status_lock);
        if (fields[2][0] == 'A' && strlen(fields[1]) >= 6 && strlen(fields[9]) == 6 &&
            strspn(fields[1], "0123456789") >= 6 && strspn(fields[9], "0123456789") == 6) {
            const char *t = fields[1], *d = fields[9];
            set_utc(2000 + (d[4]-'0')*10 + d[5]-'0', (d[2]-'0')*10 + d[3]-'0',
                    (d[0]-'0')*10 + d[1]-'0', (t[0]-'0')*10 + t[1]-'0',
                    (t[2]-'0')*10 + t[3]-'0', (t[4]-'0')*10 + t[5]-'0', "GPS");
        }
    }
    return true;
}

void gps_task(void *)
{
    char line[160];
    size_t length = 0;
    uint8_t byte;
    GpsBaudProbe probe(esp_timer_get_time());
    while (true) {
        if (probe.advance(esp_timer_get_time())) {
            uart_set_baudrate(UART_NUM_1, probe.baud);
            uart_flush_input(UART_NUM_1);
            length = 0;
            printf("KoRoFo GPS: trying %d baud.\n", probe.baud);
        }
        if (uart_read_bytes(UART_NUM_1, &byte, 1, pdMS_TO_TICKS(100)) != 1) continue;
        if (byte == '$') { line[0] = '$'; length = 1; }
        else if (length && byte == '\n') {
            if (line[length-1] == '\r') length--;
            line[length] = 0;
            if (parse_nmea(line) && !probe.locked) {
                probe.locked = true;
                printf("KoRoFo GPS: receiving NMEA at %d baud.\n", probe.baud);
            }
            length = 0;
        } else if (length && length < sizeof(line)-1) line[length++] = byte;
        else length = 0;
    }
}

void wifi_event(void *, esp_event_base_t base, int32_t id, void *event_data)
{
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        wifi_has_ip = true;
        if (wifi_worker) xTaskNotifyGive(wifi_worker);
        puts("KoRoFo Wi-Fi connected.");
        if (!network_time_started) {
            esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
            config.sync_cb = [](struct timeval *) {
                puts("KoRoFo clock synchronized from network.");
                if (xTaskCreate(save_network_time_task, "korofo_rtc", 3072, nullptr, 3, nullptr) != pdPASS)
                    puts("KoRoFo could not schedule RTC update.");
            };
            if (esp_netif_sntp_init(&config) == ESP_OK) network_time_started = true;
            else puts("KoRoFo network time initialization failed.");
        }
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_has_ip = false;
        if (wifi_worker) xTaskNotifyGive(wifi_worker);
        const auto *event = static_cast<const wifi_event_sta_disconnected_t *>(event_data);
        printf("KoRoFo Wi-Fi disconnected (reason %u).\n", event ? event->reason : 0);
    }
}

void wifi_reconnect_task(void *)
{
    unsigned retry_ms = KoRoFoWifi::initial_retry_ms;
    while (true) {
        if (wifi_has_ip.load()) {
            retry_ms = KoRoFoWifi::initial_retry_ms;
            wifi_retry_requested = false;
            // Sleep until the driver reports a connection change.
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            continue;
        }
        esp_err_t error = esp_wifi_connect();
        if (error == ESP_OK) {
            // Wait for an IP or a failure event before scheduling another attempt.
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(30000));
            if (wifi_has_ip.load()) continue;
        }
        // Notifications from a failed attempt must not bypass the backoff.
        const TickType_t start = xTaskGetTickCount();
        const TickType_t wait = pdMS_TO_TICKS(retry_ms);
        wifi_backing_off = true;
        while (!wifi_has_ip.load()) {
            if (wifi_retry_requested.exchange(false)) break;
            TickType_t elapsed = xTaskGetTickCount() - start;
            if (elapsed >= wait) break;
            ulTaskNotifyTake(pdTRUE, wait - elapsed);
        }
        wifi_backing_off = false;
        retry_ms = KoRoFoWifi::next_retry_ms(retry_ms);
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
            bcd(time[2] & 0x3f), bcd(time[1] & 0x7f), bcd(time[0] & 0x7f), "RTC");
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

bool hardware_power_off()
{
    // LilyGO's BQ25896 shutdown sets BATFET_DIS (register 0x09, bit 5).
    // The PMIC only cuts power when USB/VBUS is absent.
    uint8_t vbus, control;
    if (!read_reg(charger, 0x11, &vbus, 1) || (vbus & 0x80) ||
        !read_reg(charger, 0x09, &control, 1)) return false;
    return write_reg(charger, 0x09, control | 0x20);
}

bool hardware_wifi_connected() { return wifi_has_ip.load(); }
void hardware_request_wifi_reconnect()
{
    if (!wifi_has_ip.load() && wifi_worker && wifi_backing_off.load()) {
        wifi_retry_requested = true;
        xTaskNotifyGive(wifi_worker);
    }
}

UsbPowerState hardware_usb_power_state()
{
    uint8_t value;
    if (!read_reg(charger, 0x11, &value, 1)) return UsbPowerState::Unknown;
    return value & 0x80 ? UsbPowerState::Connected : UsbPowerState::Disconnected;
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
    // ESP-IDF defaults to modem power saving. Keep it enabled explicitly.
    if (esp_wifi_set_ps(WIFI_PS_MIN_MODEM) != ESP_OK) puts("KoRoFo could not set Wi-Fi power saving.");
    if (xTaskCreate(wifi_reconnect_task, "korofo_wifi", 3072, nullptr, 3, &wifi_worker) != pdPASS)
        puts("KoRoFo could not start Wi-Fi connection task.");
}

KoRoFoStatus hardware_status()
{
    KoRoFoStatus result;
    portENTER_CRITICAL(&status_lock);
    result = status;
    const int64_t last_fix = last_gps_us;
    const int64_t course_fix = last_course_us;
    portEXIT_CRITICAL(&status_lock);
    const int64_t now = esp_timer_get_time();
    if (!last_fix || now - last_fix > 10000000) result.gps_fix = false;
    result.gps_has_course = result.gps_fix && course_fix && now - course_fix <= 3000000;
    result.gps_fix_us = last_fix;
    // Status is read on the UI task. Cache slow-changing power readings between polls.
    static int64_t last_battery_us = -1, last_usb_us = -1;
    static int battery_percent = -1;
    static bool usb_connected = false;
    if (KoRoFoPower::poll_due(now, last_battery_us, KoRoFoPower::battery_interval_us)) {
        last_battery_us = now;
        battery_percent = -1;
        uint8_t bytes[2];
        if (read_reg(gauge, 0x2c, bytes, 2)) {
            int percent = bytes[0] | (bytes[1] << 8);
            battery_percent = percent <= 100 ? percent : -1;
        }
    }
    if (KoRoFoPower::poll_due(now, last_usb_us, KoRoFoPower::usb_interval_us)) {
        last_usb_us = now;
        auto usb = hardware_usb_power_state();
        if (usb != UsbPowerState::Unknown) usb_connected = usb == UsbPowerState::Connected;
    }
    result.battery_percent = battery_percent;
    result.usb_connected = usb_connected;
    result.wifi_connected = hardware_wifi_connected();
    return result;
}
