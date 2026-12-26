// An opt-in, one-client access point. The only writable resource is a new
// validated score. No station mode, stored network credentials or external web assets.
#include "transfer.h"
#include "score_store.h"
#include "sd_card.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

extern const char html[] asm("_binary_transfer_html_start");
extern const char script[] asm("_binary_transfer_js_start");
extern const char score_js[] asm("_binary_score_js_start");
extern const char compare_js[] asm("_binary_compare_js_start");

static httpd_handle_t server;
static esp_netif_t *ap;
static bool wifi_ready, wifi_started;
static atomic_bool closing;
static catalog_t *library;
static char origin[24], token[33];
static transfer_log_hooks_t log_hooks;

void transfer_set_log_hooks(transfer_log_hooks_t hooks)
{
    log_hooks = hooks;
}

static esp_err_t reject(httpd_req_t *req, const char *status, const char *error)
{
    char json[48];
    snprintf(json, sizeof(json), "{\"error\":\"%s\"}", error);
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Connection", "close");
    httpd_resp_sendstr(req, json);
    // In particular do not consume the rest of a rejected, oversized body.
    return ESP_FAIL;
}

static bool matches(httpd_req_t *req, const char *header, const char *expected)
{
    char value[64];
    return httpd_req_get_hdr_value_str(req, header, value, sizeof(value)) == ESP_OK &&
           !strcmp(value, expected);
}

static esp_err_t list_scores(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    char line[320];
    snprintf(line, sizeof(line), "{\"token\":\"%s\",\"limit\":%d,\"full\":%s,\"songs\":[",
             token, CATALOG_LIMIT, score_store_full(library) ? "true" : "false");
    if (httpd_resp_sendstr_chunk(req, line) != ESP_OK) return ESP_FAIL;
    for (unsigned i = 0; i < library->count; ++i) {
        const card_score_t *s = &library->entries[i].score;
        // The score reader already guarantees valid UTF-8 with no control bytes.
        char title[sizeof(s->title)*2], *p = title;
        for (const char *c = s->title; *c; ++c) {
            if (*c == '"' || *c == '\\') *p++ = '\\';
            *p++ = *c;
        }
        *p = 0;
        snprintf(line, sizeof(line), "%s{\"title\":\"%s\",\"measures\":%u,\"groups\":%u,\"bpm\":%u%s}",
                 i ? "," : "", title, (unsigned)s->measures, (unsigned)s->groups, (unsigned)s->bpm,
                 s->pickup ? ",\"pickup\":true" : "");
        if (httpd_resp_sendstr_chunk(req, line) != ESP_OK) return ESP_FAIL;
    }
    if (httpd_resp_sendstr_chunk(req, "]}") != ESP_OK) return ESP_FAIL;
    return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t upload(httpd_req_t *req)
{
    if (!matches(req, "Origin", origin) || !matches(req, "X-Piano-Session", token)) {
        return reject(req, "403 Forbidden", "session");
    }
    if (!matches(req, "Content-Type", "application/json")) {
        return reject(req, "415 Unsupported Media Type", "invalid");
    }
    size_t length = req->content_len;
    if (!length || length > CARD_SCORE_MAX_BYTES) return reject(req, "413 Payload Too Large", "size");
    if (score_store_full(library)) return reject(req, "409 Conflict", "full");
    uint8_t *data = heap_caps_malloc(length, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!data && length <= 32768) data = malloc(length);
    if (!data) return reject(req, "503 Service Unavailable", "memory");

    int64_t deadline = esp_timer_get_time() + 30000000;
    size_t used = 0;
    while (used < length && !atomic_load(&closing) && esp_timer_get_time() < deadline) {
        int n = httpd_req_recv(req, (char *)data + used, length - used);
        if (n <= 0) break;
        used += n;
    }
    if (used != length || atomic_load(&closing)) {
        free(data);
        return reject(req, "408 Request Timeout", "session");
    }
    store_status_t rc = score_store_add(SD_MOUNT_PATH "/scores", library, data, length);
    free(data);
    switch (rc) {
    case STORE_OK: return list_scores(req);
    case STORE_INVALID: return reject(req, "400 Bad Request", "invalid");
    case STORE_DUPLICATE: return reject(req, "409 Conflict", "duplicate");
    case STORE_FULL: return reject(req, "409 Conflict", "full");
    default: return reject(req, "500 Internal Server Error", "card");
    }
}

static esp_err_t send_stats(httpd_req_t *req)
{
    practice_log_t snap;
    practice_log_init(&snap, LOG_DEFAULT_DAY, false);
    if (log_hooks.snapshot) log_hooks.snapshot(&snap);
    int y = 2026, m = 1, d = 1;
    practice_log_day_to_date(snap.today_day, &y, &m, &d);
    httpd_resp_set_type(req, "application/json");
    char head[192];
    snprintf(head, sizeof(head),
             "{\"today\":\"%04d-%02d-%02d\",\"synced\":%s,\"todayMin\":%u,"
             "\"streak\":%u,\"totalMin\":%u,\"pomodoros\":%u,\"days\":[",
             y, m, d, snap.time_synced ? "true" : "false",
             (unsigned)snap.minutes[0], (unsigned)practice_log_streak(&snap),
             (unsigned)snap.total_minutes, (unsigned)snap.pomodoros_today);
    if (httpd_resp_sendstr_chunk(req, head) != ESP_OK) return ESP_FAIL;
    char buf[128];
    size_t used = 0;
    for (unsigned i = 0; i < 112; ++i) {
        int n = snprintf(buf + used, sizeof(buf) - used, "%s%u", i ? "," : "",
                         (unsigned)practice_log_day_minutes(&snap, i));
        used += (size_t)n;
        if (used > sizeof(buf) - 16) {
            if (httpd_resp_send_chunk(req, buf, (ssize_t)used) != ESP_OK) return ESP_FAIL;
            used = 0;
        }
    }
    if (used && httpd_resp_send_chunk(req, buf, (ssize_t)used) != ESP_OK) return ESP_FAIL;
    if (httpd_resp_sendstr_chunk(req, "]}") != ESP_OK) return ESP_FAIL;
    return httpd_resp_send_chunk(req, NULL, 0);
}

static bool parse_int_field(const char *json, const char *key, int *out)
{
    char needle[20];
    snprintf(needle, sizeof(needle), "\"%s\":", key);
    const char *p = strstr(json, needle);
    if (!p) return false;
    p += strlen(needle);
    while (*p == ' ') ++p;
    if (*p < '0' || *p > '9') return false;
    int v = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p++ - '0');
        if (v > 9999) return false;
    }
    *out = v;
    return true;
}

static esp_err_t sync_time_req(httpd_req_t *req)
{
    if (!matches(req, "Origin", origin) || !matches(req, "X-Piano-Session", token)) {
        return reject(req, "403 Forbidden", "session");
    }
    if (!req->content_len || req->content_len > 160) {
        return reject(req, "400 Bad Request", "invalid");
    }
    char body[164];
    size_t got = 0;
    while (got < req->content_len) {
        int n = httpd_req_recv(req, body + got, req->content_len - got);
        if (n <= 0) return reject(req, "408 Request Timeout", "session");
        got += (size_t)n;
    }
    body[got] = 0;
    int y = 0, m = 0, d = 0, hh = 0, mm = 0, ss = 0;
    if (!parse_int_field(body, "year", &y) || !parse_int_field(body, "month", &m) ||
        !parse_int_field(body, "day", &d) || !parse_int_field(body, "hour", &hh) ||
        !parse_int_field(body, "min", &mm) || !parse_int_field(body, "sec", &ss)) {
        return reject(req, "400 Bad Request", "invalid");
    }
    if (log_hooks.sync_time) log_hooks.sync_time(y, m, d, hh, mm, ss);
    return send_stats(req);
}

static esp_err_t serve(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(req, "Content-Security-Policy",
                       "default-src 'self'; style-src 'unsafe-inline'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'");
    if (atomic_load(&closing) || !matches(req, "Host", origin + strlen("http://"))) {
        return reject(req, "403 Forbidden", "session");
    }
    if (req->method == HTTP_POST) {
        if (!strcmp(req->uri, "/api/time")) return sync_time_req(req);
        return upload(req);
    }
    if (!req->user_ctx) {
        if (!strcmp(req->uri, "/api/stats")) return send_stats(req);
        return list_scores(req);
    }
    httpd_resp_set_type(req, req->user_ctx == html ? "text/html; charset=utf-8" : "text/javascript; charset=utf-8");
    return httpd_resp_sendstr(req, req->user_ctx);
}

static bool add_route(const char *uri, httpd_method_t method, const char *asset)
{
    httpd_uri_t route = {.uri = uri, .method = method, .handler = serve, .user_ctx = (void *)asset};
    return httpd_register_uri_handler(server, &route) == ESP_OK;
}

void transfer_stop(void)
{
    atomic_store(&closing, true);
    // Never detach the filesystem under a running request. Allow an in-progress
    // write to finish even when the user has already tapped the exit button.
    if (server) {
        while (httpd_stop(server) != ESP_OK) vTaskDelay(pdMS_TO_TICKS(100));
        server = NULL;
    }
    if (wifi_started) esp_wifi_stop();
    if (wifi_ready) esp_wifi_deinit();
    wifi_started = wifi_ready = false;
    if (ap) esp_netif_destroy_default_wifi(ap);
    ap = NULL;
    library = NULL;
    memset(token, 0, sizeof(token));
}

bool transfer_start(catalog_t *catalog, transfer_info_t *out)
{
    static bool net_ready;
    if (server || !catalog || !out) return false;
    if (!net_ready) {
        if (esp_netif_init() != ESP_OK) return false;
        esp_err_t rc = esp_event_loop_create_default();
        if (rc != ESP_OK && rc != ESP_ERR_INVALID_STATE) return false;
        net_ready = true;
    }
    esp_netif_config_t net = ESP_NETIF_DEFAULT_WIFI_AP();
    ap = esp_netif_new(&net);
    if (!ap) return false;
    if (esp_netif_attach_wifi_ap(ap) != ESP_OK) {
        esp_netif_destroy_default_wifi(ap);
        ap = NULL;
        return false;
    }
    if (esp_wifi_set_default_wifi_ap_handlers() != ESP_OK) goto fail;
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    init.nvs_enable = 0;
    if (esp_wifi_init(&init) != ESP_OK) goto fail;
    wifi_ready = true;
    if (esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK ||
        esp_wifi_set_mode(WIFI_MODE_AP) != ESP_OK) goto fail;

    // BLE is already enabled. Avoid lookalikes on the monochrome display.
    static const char alphabet[] = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";
    _Static_assert(sizeof(alphabet) == 33, "password alphabet must have 32 characters");
    uint8_t random[30];
    esp_fill_random(random, sizeof(random));
    snprintf(out->ssid, sizeof(out->ssid), "Piano-%02X%02X", random[0], random[1]);
    for (unsigned i = 0; i < 12; ++i) out->password[i] = alphabet[random[2+i] & 31];
    out->password[12] = 0;
    for (unsigned i = 0; i < 16; ++i) snprintf(token+2*i, 3, "%02x", random[14+i]);

    wifi_config_t config = {.ap = {.channel = 6, .max_connection = 1, .authmode = WIFI_AUTH_WPA2_PSK}};
    strcpy((char *)config.ap.ssid, out->ssid);
    strcpy((char *)config.ap.password, out->password);
    if (esp_wifi_set_config(WIFI_IF_AP, &config) != ESP_OK || esp_wifi_start() != ESP_OK) goto fail;
    wifi_started = true;
    esp_netif_ip_info_t ip;
    if (esp_netif_get_ip_info(ap, &ip) != ESP_OK || !ip.ip.addr) goto fail;
    snprintf(out->address, sizeof(out->address), IPSTR, IP2STR(&ip.ip));
    snprintf(origin, sizeof(origin), "http://%s", out->address);

    library = catalog;
    atomic_store(&closing, false);
    httpd_config_t http = HTTPD_DEFAULT_CONFIG();
    http.stack_size = 10240;
    http.max_open_sockets = 4;
    http.lru_purge_enable = true;
    http.recv_wait_timeout = http.send_wait_timeout = 2;
    if (httpd_start(&server, &http) == ESP_OK &&
        add_route("/", HTTP_GET, html) && add_route("/compare.js", HTTP_GET, compare_js) &&
        add_route("/score.js", HTTP_GET, score_js) && add_route("/transfer.js", HTTP_GET, script) &&
        add_route("/api/library", HTTP_GET, NULL) && add_route("/api/scores", HTTP_POST, NULL) &&
        add_route("/api/stats", HTTP_GET, NULL) && add_route("/api/time", HTTP_POST, NULL)) {
        return true;
    }
fail:
    transfer_stop();
    return false;
}
