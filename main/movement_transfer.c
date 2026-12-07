#include "movement_transfer.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bootloader_random.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "mbedtls/md.h"
#include "movement_backup.h"
#include "nvs_flash.h"

#define SECOND_US INT64_C(1000000)
#define SESSION_US (120 * SECOND_US)
#define RESPONSE_GRACE_US (2 * SECOND_US)

extern const char transfer_page[] __asm__("_binary_movement_transfer_html_start");

// These response strings are drawn by the browser's font.
static const char use_device_address[] = "请使用设备屏幕上的地址"; // glyph-check: ignore
static const char closed_transfer[] = "本次传输已结束，请在设备上重新开启热点"; // glyph-check: ignore
static const char out_of_memory[] = "设备内存不足，请稍后重试"; // glyph-check: ignore
static const char export_failed[] = "无法生成备份"; // glyph-check: ignore
static const char use_backup_page[] = "请从备份页面发送文件"; // glyph-check: ignore
static const char invalid_size[] = "备份文件大小不正确"; // glyph-check: ignore
static const char incomplete_file[] = "文件未收完整，请重试"; // glyph-check: ignore
static const char invalid_file[] = "备份格式有误或文件已损坏"; // glyph-check: ignore
static const char upload_received[] = "备份已接收，请在设备上确认导入"; // glyph-check: ignore

static httpd_handle_t s_server;
static esp_netif_t *s_ap;
static bool s_network_initialized, s_event_loop_ready, s_wifi_initialized, s_wifi_running;
static uint8_t s_credential_key[32];
static atomic_bool s_accepting;
static atomic_int s_event;
// These fields are immutable while serving, or published once with s_event.
static const movement_log_t *s_log;
static int64_t s_deadline, s_finished_at;
static uint32_t *s_upload;
static unsigned s_upload_count;

void movement_transfer_seed(void)
{
    bootloader_random_enable();
    esp_fill_random(s_credential_key, sizeof(s_credential_key));
    bootloader_random_disable();
}

static bool make_credentials(movement_transfer_network_t *network)
{
    static const char alphabet[] = "0123456789abcdefghjkmnpqrstvwxyz";
    uint8_t derived[32];
    int64_t now = esp_timer_get_time();
    const mbedtls_md_info_t *sha256 = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (!sha256 || mbedtls_md_hmac(sha256, s_credential_key, sizeof(s_credential_key),
                                  (const uint8_t *)&now, sizeof(now), derived) != 0) {
        return false;
    }
    snprintf(network->ssid, sizeof(network->ssid), "Passport-TD-%02x%02x",
             (unsigned)derived[12], (unsigned)derived[13]);
    for (size_t i = 0; i < sizeof(network->password) - 1; ++i) {
        network->password[i] = alphabet[derived[i] & 31u];
    }
    network->password[sizeof(network->password) - 1] = '\0';
    return true;
}

static bool accepting_requests(void)
{
    return atomic_load(&s_accepting) && atomic_load(&s_event) == MOVEMENT_TRANSFER_ACTIVE &&
           esp_timer_get_time() < s_deadline;
}

static esp_err_t reply_error(httpd_req_t *request, const char *status, const char *message)
{
    httpd_resp_set_status(request, status);
    httpd_resp_set_type(request, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(request, "Connection", "close");
    httpd_resp_sendstr(request, message);
    // Close the connection without draining a rejected request body.
    return ESP_FAIL;
}

static bool check_request(httpd_req_t *request)
{
    char host[sizeof(MOVEMENT_TRANSFER_HOST ":80")];
    if (httpd_req_get_hdr_value_str(request, "Host", host, sizeof(host)) != ESP_OK ||
        (strcmp(host, MOVEMENT_TRANSFER_HOST) && strcmp(host, MOVEMENT_TRANSFER_HOST ":80"))) {
        reply_error(request, "403 Forbidden", use_device_address);
        return false;
    }
    if (!accepting_requests()) {
        reply_error(request, "409 Conflict", closed_transfer);
        return false;
    }
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    httpd_resp_set_hdr(request, "X-Content-Type-Options", "nosniff");
    return true;
}

static void finish_transfer(movement_transfer_event_t event)
{
    s_finished_at = esp_timer_get_time();
    atomic_store(&s_event, event);
}

static esp_err_t serve_page(httpd_req_t *request)
{
    if (!check_request(request)) {
        return ESP_FAIL;
    }
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Content-Security-Policy",
        "default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; "
        "connect-src 'self'; base-uri 'none'; frame-ancestors 'none'");
    return httpd_resp_sendstr(request, transfer_page);
}

static esp_err_t export_backup(httpd_req_t *request)
{
    if (!check_request(request)) {
        return ESP_FAIL;
    }
    size_t size = movement_backup_size(s_log);
    uint8_t *data = malloc(size);
    if (!data) {
        return reply_error(request, "503 Service Unavailable", out_of_memory);
    }
    if (!movement_backup_write(s_log, data, size)) {
        free(data);
        return reply_error(request, "500 Internal Server Error", export_failed);
    }
    httpd_resp_set_type(request, "application/octet-stream");
    httpd_resp_set_hdr(request, "Content-Disposition", "attachment; filename=passport-td.tdbak");
    esp_err_t error = httpd_resp_send(request, (const char *)data, size);
    free(data);
    if (error == ESP_OK) {
        finish_transfer(MOVEMENT_TRANSFER_EXPORTED);
    }
    return error;
}

static esp_err_t import_backup(httpd_req_t *request)
{
    if (!check_request(request)) {
        return ESP_FAIL;
    }
    // Ordinary cross-origin forms cannot set this header. Cross-origin fetch
    // would require a CORS preflight, which the server does not allow.
    char intent[2];
    if (httpd_req_get_hdr_value_str(request, "X-Passport-Transfer", intent, sizeof(intent)) != ESP_OK ||
        strcmp(intent, "1")) {
        return reply_error(request, "403 Forbidden", use_backup_page);
    }
    size_t size = request->content_len;
    if (size < MOVEMENT_BACKUP_HEADER_SIZE || size > MOVEMENT_BACKUP_MAX_SIZE) {
        return reply_error(request, "400 Bad Request", invalid_size);
    }
    uint8_t *data = malloc(size);
    if (!data) {
        return reply_error(request, "503 Service Unavailable", out_of_memory);
    }
    for (size_t received = 0; received < size;) {
        int bytes = accepting_requests() ?
                    httpd_req_recv(request, (char *)data + received, size - received) : 0;
        if (bytes <= 0) {
            free(data);
            return reply_error(request, "408 Request Timeout", incomplete_file);
        }
        received += (size_t)bytes;
    }
    unsigned count;
    uint32_t *stamps = (uint32_t *)data;
    if (!movement_backup_read(data, size, stamps, MOVEMENT_CAPACITY, &count)) {
        free(data);
        return reply_error(request, "400 Bad Request", invalid_file);
    }
    if (!accepting_requests()) {
        free(data);
        return reply_error(request, "409 Conflict", closed_transfer);
    }

    s_upload = stamps;
    s_upload_count = count;
    finish_transfer(MOVEMENT_TRANSFER_UPLOADED);
    httpd_resp_set_type(request, "text/plain; charset=utf-8");
    return httpd_resp_sendstr(request, upload_received);
}

static esp_err_t start_server(void)
{
    static const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = serve_page},
        {.uri = "/backup", .method = HTTP_GET, .handler = export_backup},
        {.uri = "/restore", .method = HTTP_POST, .handler = import_backup},
    };
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = sizeof(routes) / sizeof(*routes);
    config.max_open_sockets = 3;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = 2;
    config.send_wait_timeout = 2;
    esp_err_t error = httpd_start(&s_server, &config);
    for (unsigned i = 0; error == ESP_OK && i < sizeof(routes) / sizeof(*routes); ++i) {
        error = httpd_register_uri_handler(s_server, &routes[i]);
    }
    return error;
}

static esp_err_t prepare_network(void)
{
    if (!s_network_initialized) {
        // The default NVS is used only for PHY calibration. Records live separately.
        esp_err_t error = nvs_flash_init();
        if (error != ESP_OK) {
            return error;
        }
        error = esp_netif_init();
        if (error != ESP_OK) {
            return error;
        }
        s_network_initialized = true;
    }
    if (!s_event_loop_ready) {
        esp_err_t error = esp_event_loop_create_default();
        if (error != ESP_OK) {
            return error;
        }
        s_event_loop_ready = true;
    }

    esp_netif_config_t netif_config = ESP_NETIF_DEFAULT_WIFI_AP();
    s_ap = esp_netif_new(&netif_config);
    if (!s_ap) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t error = esp_netif_attach_wifi_ap(s_ap);
    return error == ESP_OK ? esp_wifi_set_default_wifi_ap_handlers() : error;
}

esp_err_t movement_transfer_start(const movement_log_t *log, movement_transfer_network_t *network)
{
    if (s_server || s_ap || s_wifi_initialized || s_upload) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!make_credentials(network)) {
        return ESP_FAIL;
    }
    esp_err_t error = prepare_network();
    if (error != ESP_OK) {
        return error;
    }
    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    config.nvs_enable = 0;
    error = esp_wifi_init(&config);
    if (error != ESP_OK) {
        return error;
    }
    s_wifi_initialized = true;
    wifi_config_t ap = {
        .ap = {
            .channel = 1,
            .max_connection = 1,
            .authmode = WIFI_AUTH_WPA2_PSK,
            .pairwise_cipher = WIFI_CIPHER_TYPE_CCMP,
        },
    };
    memcpy(ap.ap.ssid, network->ssid, sizeof(network->ssid));
    memcpy(ap.ap.password, network->password, sizeof(network->password));
    error = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (error == ESP_OK) {
        error = esp_wifi_set_mode(WIFI_MODE_AP);
    }
    if (error == ESP_OK) {
        error = esp_wifi_set_config(WIFI_IF_AP, &ap);
    }
    if (error != ESP_OK) {
        return error;
    }

    s_log = log;
    s_deadline = esp_timer_get_time() + SESSION_US;
    atomic_store(&s_event, MOVEMENT_TRANSFER_ACTIVE);
    atomic_store(&s_accepting, true);
    error = start_server();
    if (error != ESP_OK) {
        return error;
    }
    s_wifi_running = true;
    return esp_wifi_start();
}

movement_transfer_event_t movement_transfer_poll(int64_t now, unsigned *seconds_left)
{
    movement_transfer_event_t event = atomic_load(&s_event);
    // Let the browser receive the response before stopping the AP.
    if (event != MOVEMENT_TRANSFER_ACTIVE) {
        *seconds_left = 0;
        return now >= s_finished_at + RESPONSE_GRACE_US ? event : MOVEMENT_TRANSFER_ACTIVE;
    }
    int64_t remaining = s_deadline - now;
    if (remaining <= 0) {
        *seconds_left = 0;
        return MOVEMENT_TRANSFER_EXPIRED;
    }
    *seconds_left = (unsigned)((remaining + SECOND_US - 1) / SECOND_US);
    return MOVEMENT_TRANSFER_ACTIVE;
}

esp_err_t movement_transfer_stop(uint32_t **stamps, unsigned *count)
{
    atomic_store(&s_accepting, false);
    esp_err_t error = ESP_OK;
    if (s_wifi_running) {
        error = esp_wifi_stop();
        if (error == ESP_OK || error == ESP_ERR_WIFI_NOT_STARTED || error == ESP_ERR_WIFI_NOT_INIT) {
            s_wifi_running = false;
            error = ESP_OK;
        }
    }
    if (s_server) {
        esp_err_t http_error = httpd_stop(s_server);
        if (http_error == ESP_OK) {
            s_server = NULL;
        } else {
            error = http_error;
        }
    }
    if (error != ESP_OK) {
        return error;
    }
    if (s_wifi_initialized) {
        error = esp_wifi_deinit();
        if (error != ESP_OK && error != ESP_ERR_WIFI_NOT_INIT) {
            return error;
        }
        s_wifi_initialized = false;
    }
    if (s_ap) {
        esp_netif_destroy_default_wifi(s_ap);
        s_ap = NULL;
    }
    if (stamps) {
        *stamps = s_upload;
        *count = s_upload_count;
    } else {
        free(s_upload);
    }
    s_upload = NULL;
    s_upload_count = 0;
    s_log = NULL;
    return ESP_OK;
}
