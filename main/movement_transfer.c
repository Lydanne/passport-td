#include "movement_transfer.h"

#include <fcntl.h>
#include <inttypes.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "lwip/sockets.h"
#include "movement_backup.h"
#include "movement_dns.h"
#include "nvs_flash.h"

#define SECOND_US INT64_C(1000000)
#define CLOCK_SESSION_US (60 * SECOND_US)
#define RESPONSE_GRACE_US (2 * SECOND_US)

enum { RECORDS_PER_PAGE = 16, PREVIEW_ID_DIGITS = 16 };

extern const char transfer_page[] __asm__("_binary_movement_transfer_html_start");

// These response strings are drawn by the browser's font.
static const char use_device_address[] = "请使用设备屏幕上的地址"; // glyph-check: ignore
static const char closed_transfer[] = "本次传输已结束，请在设备上重新开启热点"; // glyph-check: ignore
static const char out_of_memory[] = "设备内存不足，请稍后重试"; // glyph-check: ignore
static const char export_failed[] = "无法生成备份"; // glyph-check: ignore
static const char use_device_page[] = "请从设备网页发起操作"; // glyph-check: ignore
static const char invalid_size[] = "备份文件大小不正确"; // glyph-check: ignore
static const char incomplete_file[] = "文件未收完整，请重试"; // glyph-check: ignore
static const char invalid_file[] = "备份格式有误或文件已损坏"; // glyph-check: ignore
static const char busy_data[] = "设备正在处理，请稍后重试"; // glyph-check: ignore
static const char pending_import[] = "请先确认或取消当前导入"; // glyph-check: ignore
static const char invalid_action[] = "操作参数无效，请刷新记录后重试"; // glyph-check: ignore
static const char stale_records[] = "记录已更新，请刷新列表后重试"; // glyph-check: ignore
static const char stale_preview[] = "备份导入已变更，请刷新网页后查看"; // glyph-check: ignore
static const char no_pending_import[] = "当前没有待确认的导入"; // glyph-check: ignore
static const char invalid_clock[] = "手机时间无效，请检查日期和时间"; // glyph-check: ignore
static const char clock_received[] = "已发送手机时间，请查看设备屏幕"; // glyph-check: ignore

static httpd_handle_t s_server;
static esp_netif_t *s_ap;
static int s_dns_socket = -1;
static uint32_t s_portal_address;
static bool s_network_initialized, s_event_loop_ready, s_wifi_initialized, s_wifi_running;
static atomic_bool s_accepting, s_needs_clock, s_clock_pending, s_clock_finished;
static const movement_log_t *s_log;
static int64_t s_deadline, s_finished_at;
// WORKING passes the request and exclusive access to the journal to the app.
static atomic_int s_data_status;
static atomic_uint s_data_count;
static movement_data_request_t s_data_request;
static uint32_t s_data_revision;
// Owned by the HTTP task. Keep advancing across hotspot sessions in the same boot.
static uint64_t s_preview_generation;
// The HTTP task publishes this once per session using s_clock_pending.
static movement_clock_sample_t s_phone_clock;

static bool accepting_requests(void)
{
    return atomic_load(&s_accepting) &&
           (s_log || (!atomic_load(&s_clock_finished) && esp_timer_get_time() < s_deadline));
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

static bool local_host(httpd_req_t *request)
{
    char host[sizeof(MOVEMENT_TRANSFER_HOST ":80")];
    return httpd_req_get_hdr_value_str(request, "Host", host, sizeof(host)) == ESP_OK &&
           (!strcmp(host, MOVEMENT_TRANSFER_HOST) || !strcmp(host, MOVEMENT_TRANSFER_HOST ":80"));
}

static bool check_request(httpd_req_t *request)
{
    if (!local_host(request)) {
        reply_error(request, "403 Forbidden", use_device_address);
        return false;
    }
    if (!accepting_requests()) {
        reply_error(request, "409 Conflict", closed_transfer);
        return false;
    }
    if (request->method == HTTP_POST) {
        // Cross-origin forms cannot set this header and the server has no CORS preflight.
        char intent[2];
        if (httpd_req_get_hdr_value_str(request, "X-Passport-Transfer", intent, sizeof(intent)) != ESP_OK ||
            strcmp(intent, "1")) {
            reply_error(request, "403 Forbidden", use_device_page);
            return false;
        }
    }
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    httpd_resp_set_hdr(request, "X-Content-Type-Options", "nosniff");
    return true;
}

static bool receive_body(httpd_req_t *request, char *data, size_t size)
{
    for (size_t received = 0; received < size;) {
        int bytes = accepting_requests() ?
                    httpd_req_recv(request, data + received, size - received) : 0;
        if (bytes <= 0) {
            return false;
        }
        received += (size_t)bytes;
    }
    return true;
}

static bool check_data_request(httpd_req_t *request, bool changes_records)
{
    if (!check_request(request)) {
        return false;
    }
    int status = atomic_load(&s_data_status);
    if (status == MOVEMENT_DATA_WORKING) {
        reply_error(request, "409 Conflict", busy_data);
        return false;
    }
    if (changes_records && status == MOVEMENT_DATA_PREVIEW) {
        reply_error(request, "409 Conflict", pending_import);
        return false;
    }
    return true;
}

static esp_err_t queue_data_request(httpd_req_t *request, movement_data_request_t command)
{
    s_data_request = command;
    atomic_store(&s_data_status, MOVEMENT_DATA_WORKING);
    httpd_resp_set_status(request, "202 Accepted");
    if (command.action == MOVEMENT_DATA_PREVIEW_IMPORT) {
        char body[sizeof("{\"preview\":\"\"}") + PREVIEW_ID_DIGITS];
        snprintf(body, sizeof(body), "{\"preview\":\"%016" PRIx64 "\"}", s_preview_generation);
        httpd_resp_set_type(request, "application/json");
        return httpd_resp_sendstr(request, body);
    }
    return httpd_resp_send(request, NULL, 0);
}

static esp_err_t redirect_to_portal(httpd_req_t *request)
{
    httpd_resp_set_status(request, "302 Found");
    httpd_resp_set_hdr(request, "Location", "http://" MOVEMENT_TRANSFER_HOST "/");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_sendstr(request, "Open the device portal.");
}

static esp_err_t portal_not_found(httpd_req_t *request, httpd_err_code_t code)
{
    if (request->method == HTTP_GET && !local_host(request) && accepting_requests()) {
        return redirect_to_portal(request);
    }
    return httpd_resp_send_err(request, code, NULL);
}

static esp_err_t serve_page(httpd_req_t *request)
{
    if (!local_host(request) && accepting_requests()) {
        return redirect_to_portal(request);
    }
    if (!check_request(request)) {
        return ESP_FAIL;
    }
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Content-Security-Policy",
        "default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; "
        "connect-src 'self'; base-uri 'none'; frame-ancestors 'none'");
    return httpd_resp_sendstr(request, transfer_page);
}

static esp_err_t serve_session(httpd_req_t *request)
{
    if (!check_request(request)) {
        return ESP_FAIL;
    }
    static const char *const status_names[] = {
        [MOVEMENT_DATA_IDLE] = "idle", [MOVEMENT_DATA_WORKING] = "working", [MOVEMENT_DATA_PREVIEW] = "preview",
        [MOVEMENT_DATA_IMPORTED] = "imported", [MOVEMENT_DATA_NO_CHANGES] = "no_changes",
        [MOVEMENT_DATA_FULL] = "full", [MOVEMENT_DATA_CANCELLED] = "cancelled",
        [MOVEMENT_DATA_UPDATED] = "updated", [MOVEMENT_DATA_DELETED] = "deleted",
        [MOVEMENT_DATA_FAILED] = "failed",
    };
    int status = atomic_load(&s_data_status);
    char preview[PREVIEW_ID_DIGITS + 1] = {0};
    if (status == MOVEMENT_DATA_PREVIEW || status == MOVEMENT_DATA_IMPORTED || status == MOVEMENT_DATA_NO_CHANGES ||
        status == MOVEMENT_DATA_FULL || status == MOVEMENT_DATA_CANCELLED) {
        snprintf(preview, sizeof(preview), "%016" PRIx64, s_preview_generation);
    }
    char body[128];
    snprintf(body, sizeof(body), "{\"backup\":%s,\"clock\":%s,\"status\":\"%s\",\"count\":%u,\"preview\":\"%s\"}",
             s_log ? "true" : "false", atomic_load(&s_needs_clock) ? "true" : "false",
             status_names[status], atomic_load(&s_data_count), preview);
    httpd_resp_set_type(request, "application/json");
    return httpd_resp_sendstr(request, body);
}

static esp_err_t export_backup(httpd_req_t *request)
{
    if (!check_data_request(request, false)) {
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
    return error;
}

static esp_err_t import_backup(httpd_req_t *request)
{
    if (!check_data_request(request, true)) {
        return ESP_FAIL;
    }
    size_t size = request->content_len;
    if (size < MOVEMENT_BACKUP_HEADER_SIZE || size > MOVEMENT_BACKUP_MAX_SIZE || size % sizeof(uint32_t)) {
        return reply_error(request, "400 Bad Request", invalid_size);
    }
    // Decode stamps in place and keep the automatic fields after the encoded file.
    unsigned capacity = (size - MOVEMENT_BACKUP_HEADER_SIZE) / 4;
    if (capacity > MOVEMENT_CAPACITY) {
        capacity = MOVEMENT_CAPACITY;
    }
    uint8_t *data = malloc(size + capacity * sizeof(uint16_t));
    if (!data) {
        return reply_error(request, "503 Service Unavailable", out_of_memory);
    }
    if (!receive_body(request, (char *)data, size)) {
        free(data);
        return reply_error(request, "408 Request Timeout", incomplete_file);
    }
    movement_backup_batch_t upload = {.stamps = (uint32_t *)data, .automatic_data = (uint16_t *)(data + size)};
    if (!movement_backup_read(data, size, upload.stamps, upload.automatic_data, capacity, &upload.count)) {
        free(data);
        return reply_error(request, "400 Bad Request", invalid_file);
    }
    if (!accepting_requests()) {
        free(data);
        return reply_error(request, "409 Conflict", closed_transfer);
    }

    if (!s_preview_generation) {
        // Uploads arrive after Wi-Fi has started, when its RF feeds entropy to the RNG.
        esp_fill_random(&s_preview_generation, sizeof(s_preview_generation));
    }
    ++s_preview_generation;
    return queue_data_request(request, (movement_data_request_t){.action = MOVEMENT_DATA_PREVIEW_IMPORT,
                                                                  .upload = upload});
}

static esp_err_t decide_import(httpd_req_t *request)
{
    if (!check_data_request(request, false)) {
        return ESP_FAIL;
    }
    if (atomic_load(&s_data_status) != MOVEMENT_DATA_PREVIEW) {
        return reply_error(request, "409 Conflict", no_pending_import);
    }
    char query[sizeof("preview=") + PREVIEW_ID_DIGITS];
    char requested[PREVIEW_ID_DIGITS + 1], current[PREVIEW_ID_DIGITS + 1];
    snprintf(current, sizeof(current), "%016" PRIx64, s_preview_generation);
    if (httpd_req_get_url_query_str(request, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, "preview", requested, sizeof(requested)) != ESP_OK || strcmp(requested, current)) {
        return reply_error(request, "409 Conflict", stale_preview);
    }
    char choice;
    if (request->content_len != 1 || !receive_body(request, &choice, 1) || (choice != '0' && choice != '1')) {
        return reply_error(request, "400 Bad Request", invalid_action);
    }
    movement_data_action_t action = choice == '1' ? MOVEMENT_DATA_IMPORT : MOVEMENT_DATA_CANCEL_IMPORT;
    return queue_data_request(request, (movement_data_request_t){.action = action});
}

static bool query_number(const char *query, const char *key, uint32_t *number)
{
    char value[11];
    if (httpd_query_key_value(query, key, value, sizeof(value)) != ESP_OK || value[0] < '0' || value[0] > '9') {
        return false;
    }
    char *end;
    unsigned long long parsed = strtoull(value, &end, 10);
    if (*end || parsed > UINT32_MAX) {
        return false;
    }
    *number = (uint32_t)parsed;
    return true;
}

static esp_err_t list_records(httpd_req_t *request)
{
    if (!check_data_request(request, false)) {
        return ESP_FAIL;
    }
    char query[32];
    uint32_t offset = 0;
    esp_err_t error = httpd_req_get_url_query_str(request, query, sizeof(query));
    if (error != ESP_ERR_NOT_FOUND &&
        (error != ESP_OK || !query_number(query, "offset", &offset) || offset > MOVEMENT_CAPACITY)) {
        return reply_error(request, "400 Bad Request", invalid_action);
    }

    // Each entry contains at most two uint32_t values, a BPM and a movement flag.
    char body[80 + RECORDS_PER_PAGE * 40];
    size_t used = snprintf(body, sizeof(body), "{\"revision\":%" PRIu32 ",\"entries\":[", s_data_revision);
    unsigned total = 0, written = 0;
    for (unsigned i = 0; i < s_log->count; ++i) {
        movement_record_t record = movement_log_newest(s_log, i);
        if (movement_record_visible_in_details(record) && total++ >= offset && written < RECORDS_PER_PAGE) {
            used += snprintf(body + used, sizeof(body) - used, "%s[%" PRIu32 ",%" PRIu32 ",%u,%u]",
                             written ? "," : "", s_log->last_sequence - i, record.stamp,
                             (unsigned)record.automatic_bpm, (unsigned)record.movement_saved);
            ++written;
        }
    }
    snprintf(body + used, sizeof(body) - used, "],\"total\":%u,\"pageSize\":%u}", total, (unsigned)RECORDS_PER_PAGE);
    httpd_resp_set_type(request, "application/json");
    return httpd_resp_sendstr(request, body);
}

static esp_err_t change_record(httpd_req_t *request)
{
    if (!check_data_request(request, true)) {
        return ESP_FAIL;
    }
    char query[96], action[8];
    uint32_t revision;
    movement_data_request_t command = {0};
    if (request->content_len || httpd_req_get_url_query_str(request, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, "action", action, sizeof(action)) != ESP_OK ||
        !query_number(query, "revision", &revision) || !query_number(query, "sequence", &command.sequence)) {
        return reply_error(request, "400 Bad Request", invalid_action);
    }
    if (revision != s_data_revision || !movement_log_contains(s_log, command.sequence) ||
        !movement_record_visible_in_details(movement_log_newest(s_log, s_log->last_sequence - command.sequence))) {
        return reply_error(request, "409 Conflict", stale_records);
    }
    if (!strcmp(action, "edit") && query_number(query, "stamp", &command.stamp) && movement_stamp_valid(command.stamp)) {
        command.action = MOVEMENT_DATA_EDIT;
    } else if (!strcmp(action, "delete")) {
        command.action = MOVEMENT_DATA_DELETE;
    } else {
        return reply_error(request, "400 Bad Request", invalid_action);
    }
    return queue_data_request(request, command);
}

static esp_err_t receive_clock(httpd_req_t *request)
{
    if (!check_request(request)) {
        return ESP_FAIL;
    }
    if (!atomic_load(&s_needs_clock)) {
        return reply_error(request, "409 Conflict", closed_transfer);
    }
    char digits[MOVEMENT_PHONE_TIME_MAX_DIGITS];
    size_t size = request->content_len;
    if (!size || size > sizeof(digits)) {
        return reply_error(request, "400 Bad Request", invalid_clock);
    }
    if (!receive_body(request, digits, size) || !accepting_requests()) {
        return reply_error(request, "408 Request Timeout", closed_transfer);
    }
    if (!movement_clock_parse(digits, size, esp_timer_get_time(), &s_phone_clock)) {
        return reply_error(request, "400 Bad Request", invalid_clock);
    }

    atomic_store(&s_needs_clock, false);
    atomic_store(&s_clock_pending, true);
    if (!s_log) {
        s_finished_at = esp_timer_get_time();
        atomic_store(&s_clock_finished, true);
    }
    httpd_resp_set_type(request, "text/plain; charset=utf-8");
    return httpd_resp_sendstr(request, clock_received);
}

static esp_err_t start_server(void)
{
    static const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = serve_page},
        {.uri = "/session", .method = HTTP_GET, .handler = serve_session},
        {.uri = "/clock", .method = HTTP_POST, .handler = receive_clock},
        // Register file operations only when backup was opened on the device.
        {.uri = "/backup", .method = HTTP_GET, .handler = export_backup},
        {.uri = "/restore", .method = HTTP_POST, .handler = import_backup},
        {.uri = "/restore-decision", .method = HTTP_POST, .handler = decide_import},
        {.uri = "/records", .method = HTTP_GET, .handler = list_records},
        {.uri = "/record", .method = HTTP_POST, .handler = change_record},
    };
    const size_t route_count = s_log ? sizeof(routes) / sizeof(routes[0]) : 3;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = route_count;
    config.max_open_sockets = 4;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = 2;
    config.send_wait_timeout = 2;
    esp_err_t error = httpd_start(&s_server, &config);
    for (size_t i = 0; error == ESP_OK && i < route_count; ++i) {
        error = httpd_register_uri_handler(s_server, &routes[i]);
    }
    return error == ESP_OK ? httpd_register_err_handler(s_server, HTTPD_404_NOT_FOUND, portal_not_found) : error;
}

static esp_err_t start_portal_dns(void)
{
    esp_netif_ip_info_t info;
    esp_err_t error = esp_netif_get_ip_info(s_ap, &info);
    if (error != ESP_OK) {
        return error;
    }
    const struct sockaddr_in local = {
        .sin_family = AF_INET,
        .sin_port = htons(53),
        .sin_addr.s_addr = info.ip.addr,
    };
    int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0) {
        return ESP_FAIL;
    }
    if (fcntl(fd, F_SETFL, O_NONBLOCK) == -1 || bind(fd, (const struct sockaddr *)&local, sizeof(local)) != 0) {
        close(fd);
        return ESP_FAIL;
    }

    // DHCP must advertise the portal's DNS address before the first client joins.
    esp_netif_dns_info_t dns = {.ip = {.type = ESP_IPADDR_TYPE_V4, .u_addr.ip4 = info.ip}};
    uint8_t offer_dns = 1;
    error = esp_netif_set_dns_info(s_ap, ESP_NETIF_DNS_MAIN, &dns);
    if (error == ESP_OK) {
        error = esp_netif_dhcps_option(s_ap, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER,
                                      &offer_dns, sizeof(offer_dns));
    }
    if (error != ESP_OK) {
        close(fd);
        return error;
    }
    s_portal_address = info.ip.addr;
    s_dns_socket = fd;
    return ESP_OK;
}

static void poll_portal_dns(void)
{
    if (s_dns_socket < 0) {
        return;
    }
    // Bound work per app tick. One extra byte identifies oversized requests.
    static uint8_t packet[MOVEMENT_DNS_MAX_SIZE + 1];
    for (unsigned i = 0; i < 4; ++i) {
        struct sockaddr_in peer;
        socklen_t peer_size = sizeof(peer);
        ssize_t size = recvfrom(s_dns_socket, packet, sizeof(packet), 0,
                                (struct sockaddr *)&peer, &peer_size);
        if (size < 0) {
            return;
        }
        size_t reply_size = movement_dns_reply(packet, (size_t)size, sizeof(packet), s_portal_address);
        if (reply_size) {
            sendto(s_dns_socket, packet, reply_size, 0, (const struct sockaddr *)&peer, peer_size);
        }
    }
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

esp_err_t movement_transfer_start(const movement_log_t *log, bool needs_clock,
                                  char ssid[MOVEMENT_TRANSFER_SSID_SIZE])
{
    if (s_server || s_ap || s_wifi_initialized || s_dns_socket >= 0) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t mac[6];
    esp_err_t error = esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    if (error != ESP_OK) {
        return error;
    }
    error = prepare_network();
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
            .authmode = WIFI_AUTH_OPEN,
        },
    };
    snprintf(ssid, MOVEMENT_TRANSFER_SSID_SIZE, "Passport-TD-%02x%02x%02x",
             (unsigned)mac[3], (unsigned)mac[4], (unsigned)mac[5]);
    memcpy(ap.ap.ssid, ssid, MOVEMENT_TRANSFER_SSID_SIZE);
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
    s_deadline = log ? 0 : esp_timer_get_time() + CLOCK_SESSION_US;
    s_data_revision = (uint32_t)esp_timer_get_time();
    atomic_store(&s_data_status, MOVEMENT_DATA_IDLE);
    atomic_store(&s_data_count, 0);
    atomic_store(&s_clock_finished, false);
    atomic_store(&s_needs_clock, needs_clock);
    atomic_store(&s_accepting, true);
    error = start_server();
    if (error != ESP_OK) {
        return error;
    }
    error = start_portal_dns();
    if (error != ESP_OK) {
        ESP_LOGW("movement_transfer", "Portal DNS unavailable: %s", esp_err_to_name(error));
    }
    s_wifi_running = true;
    return esp_wifi_start();
}

movement_transfer_event_t movement_transfer_poll(int64_t now, unsigned *seconds_left)
{
    *seconds_left = 0;
    if (s_log) {
        poll_portal_dns();
        return MOVEMENT_TRANSFER_ACTIVE;
    }
    // Let the browser receive the response before stopping the clock-only AP.
    if (atomic_load(&s_clock_finished)) {
        return now >= s_finished_at + RESPONSE_GRACE_US ? MOVEMENT_TRANSFER_CLOCK_RECEIVED : MOVEMENT_TRANSFER_ACTIVE;
    }
    int64_t remaining = s_deadline - now;
    if (remaining <= 0) {
        *seconds_left = 0;
        return MOVEMENT_TRANSFER_EXPIRED;
    }
    poll_portal_dns();
    *seconds_left = (unsigned)((remaining + SECOND_US - 1) / SECOND_US);
    return MOVEMENT_TRANSFER_ACTIVE;
}

bool movement_transfer_take_clock(movement_clock_sample_t *sample)
{
    if (!atomic_exchange(&s_clock_pending, false)) {
        return false;
    }
    *sample = s_phone_clock;
    return true;
}

bool movement_transfer_take_request(movement_data_request_t *request)
{
    if (atomic_load(&s_data_status) != MOVEMENT_DATA_WORKING) {
        return false;
    }
    *request = s_data_request;
    s_data_request = (movement_data_request_t){0};
    return true;
}

void movement_transfer_finish_request(movement_data_status_t status, unsigned count, bool records_changed)
{
    if (records_changed) {
        ++s_data_revision;
    }
    atomic_store(&s_data_count, count);
    atomic_store(&s_data_status, status);
}

esp_err_t movement_transfer_stop(void)
{
    atomic_store(&s_accepting, false);
    if (s_dns_socket >= 0) {
        close(s_dns_socket);
        s_dns_socket = -1;
    }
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
    free(s_data_request.upload.stamps);
    s_data_request = (movement_data_request_t){0};
    atomic_store(&s_clock_pending, false);
    s_log = NULL;
    return ESP_OK;
}
