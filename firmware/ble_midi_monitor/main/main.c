/* BLE MIDI instrument -> ESP32-S3 -> e-paper. No MIDI commands are sent to the piano. */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "ble_midi.h"
#include "ble_relay.h"
#include "audio.h"
#include "board.h"
#include "rtc.h"
#include "log_store.h"
#include "freertos/semphr.h"
#include "sd_card.h"
#include "live_refresh.h"
#include "keys.h"
#include "flow_job.h"

extern void ble_store_config_init(void);

static const char *TAG = "piano";

// Request a short interval for live piano input. The peer can update it later.
static const struct ble_gap_conn_params midi_connection = {
    .scan_itvl = BLE_GAP_SCAN_ITVL_MS(10),
    .scan_window = BLE_GAP_SCAN_WIN_MS(10),
    .itvl_min = BLE_GAP_CONN_ITVL_MS(11.25),
    .itvl_max = BLE_GAP_CONN_ITVL_MS(15),
    .supervision_timeout = BLE_GAP_INITIAL_SUPERVISION_TIMEOUT,
};

typedef struct {
    uint32_t connection, sequence;
    uint16_t len;
    bool finish;
    uint32_t take, rx_ms;
    uint8_t data[BLE_ATT_ATTR_MAX_LEN];
} notification_t;

typedef struct {
    uint32_t connection;
    live_snapshot_t group;
} note_update_t;

typedef struct {
    uint32_t connection;
    midi_mon_entry_t entry;
} mon_update_t;

static QueueHandle_t packets, views, inputs, displayed, updates, mon_packets;
static QueueHandle_t card_requests, card_results, presses, input_errors;
static QueueHandle_t compare_requests, compare_results;
static struct ble_npl_callout input_timer;
static device_picker_t picker;
static device_t selected;
static bool rejoin;
static enum { SCANNING, CHOOSING, CONNECTING, DISCOVERING, READY, SWITCHING, REJECTED, FAILED } state;
static uint8_t own_addr_type;
static int gap_event(struct ble_gap_event *event, void *arg);

// All menu commands and connection callbacks run on the NimBLE host task.
static struct {
    uint16_t conn, start, end, value, cccd;
    bool waiting_for_security;
} piano = {.conn = BLE_HS_CONN_HANDLE_NONE};

// The BLE host owns the scan list. The display gets an immutable two-row
// snapshot and returns its generation with each tap, never a live pointer.
static unsigned page, instrument_count;
static bool show_all;
static uint32_t generation;
static view_kind_t current_view;
static uint32_t connection;
static live_snapshot_t latest;
static live_refresh_t refresh;
static bool auto_open;
static relay_state_t displayed_relay;
static const char *reason;
static unsigned catalog_page;
static catalog_t library;
static lesson_t *lesson;
static guide_t guide;
static browse_t browser;
static uint16_t jump_pos;
static metro_config_t metro;
static view_kind_t metro_return;
static bool metro_has_song;
static pomo_t pomo;
static practice_log_t practice_log;
static SemaphoreHandle_t log_mutex;
static view_kind_t pomo_return;
static midi_mon_view_t midi_mon;
static view_kind_t mon_return;
static bool mon_dirty;
static int64_t last_mon_draw;
static uint32_t last_activity_ms, last_auto_tick_ms, auto_accum_ms, last_rtc_poll_ms;
static uint32_t take;
static bool paused, needs_refresh;
static int64_t last_guide_draw;
static const char *lesson_message;
static uint32_t transfer_id;
static transfer_info_t network;
static flow_t *capture, *report;
static uint32_t record_id, cursor;
static int64_t finish_deadline;
static bool drill;
enum { END_OF_TAKE = 255 };

typedef struct {
    uint32_t generation;
    bool share, cancel;
    unsigned number; // zero scans the directory, otherwise a one-based catalog index
} card_request_t;

typedef struct {
    uint32_t generation;
    lesson_status_t status;
    lesson_t *song;
    enum { SHARE_NONE, SHARE_READY, SHARE_ERROR, SHARE_EXPIRED } share;
    transfer_info_t network;
} card_result_t;

// The host does not access the catalog during a scan. Loading a selected
// song only reads the catalog and never mutates the displayed list.
static void card_task(void *arg)
{
    card_request_t request;
    for (;;) {
        if (xQueueReceive(card_requests, &request, portMAX_DELAY) != pdTRUE) continue;
        if (request.cancel) continue;
        card_result_t result = {.generation = request.generation};
        if (request.share) result.share = SHARE_ERROR;
        esp_err_t rc = sd_card_mount();
        if (rc == ESP_OK) {
            if (request.number) {
                result.status = lesson_load(SD_MOUNT_PATH "/scores",
                                            &library.entries[request.number-1], &result.song);
            } else {
                catalog_scan(SD_MOUNT_PATH "/scores", &library);
                card_request_t next;
                if (request.share && library.status != CATALOG_IO_ERROR &&
                    xQueuePeek(card_requests, &next, 0) != pdTRUE &&
                    transfer_start(&library, &result.network)) {
                    result.share = SHARE_READY;
                    xQueueSend(card_results, &result, portMAX_DELAY);
                    // A new request (including cancellation) stops the session.
                    // Leave it queued for the next iteration, after unmounting.
                    bool expired = xQueuePeek(card_requests, &next, pdMS_TO_TICKS(300000)) != pdTRUE;
                    transfer_stop();
                    result = (card_result_t){.generation = request.generation,
                                             .share = expired ? SHARE_EXPIRED : SHARE_NONE};
                }
            }
            rc = sd_card_unmount();
            if (rc != ESP_OK && !request.number) {
                memset(&library, 0, sizeof(library));
                library.status = CATALOG_IO_ERROR;
            }
        } else if (!request.number) {
            memset(&library, 0, sizeof(library));
            library.status = CATALOG_NO_CARD;
        }
        if (rc != ESP_OK) {
            ESP_LOGW(TAG, "SD card: %s", esp_err_to_name(rc));
            free(result.song);
            result.song = NULL;
            result.status = LESSON_IO_ERROR;
        }
        // Ownership passes to the host, including results for cancelled pages.
        if (!request.share || result.share != SHARE_NONE) {
            xQueueSend(card_results, &result, portMAX_DELAY);
        }
    }
}

static bool guiding(void)
{
    return current_view == VIEW_GUIDE || current_view == VIEW_GUIDE_PLAIN;
}

static bool browsing(void)
{
    return current_view == VIEW_BROWSE || current_view == VIEW_BROWSE_PLAIN;
}

static bool actively_practicing(void)
{
    return guiding() || browsing() || current_view == VIEW_FLOW ||
           current_view == VIEW_STAFF || current_view == VIEW_PLAIN;
}

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void note_activity(void)
{
    last_activity_ms = now_ms();
}

static void log_snapshot(practice_log_t *out)
{
    if (log_mutex) xSemaphoreTake(log_mutex, portMAX_DELAY);
    *out = practice_log;
    if (log_mutex) xSemaphoreGive(log_mutex);
}

static void log_sync_from_phone(int year, int month, int day, int hour, int min, int sec)
{
    (void)pcf_rtc_write_datetime(year, month, day, hour, min, sec);
    uint32_t d = practice_log_date_to_day(year, month, day);
    if (log_mutex) xSemaphoreTake(log_mutex, portMAX_DELAY);
    bool changed = practice_log_set_day(&practice_log, d, true);
    practice_log_t copy = practice_log;
    if (log_mutex) xSemaphoreGive(log_mutex);
    if (changed) log_store_save(&copy);
}

static void refresh_rtc_day(void)
{
    int y = 0, m = 0, d = 0;
    if (!pcf_rtc_read_date(&y, &m, &d)) return;
    uint32_t day = practice_log_date_to_day(y, m, d);
    if (log_mutex) xSemaphoreTake(log_mutex, portMAX_DELAY);
    bool changed = practice_log_set_day(&practice_log, day, true);
    practice_log_t copy = practice_log;
    if (log_mutex) xSemaphoreGive(log_mutex);
    if (changed) log_store_save(&copy);
}

static void send_view(void);

static void tick_practice_timers(void)
{
    uint32_t ms = now_ms();
    if (ms - last_rtc_poll_ms >= 60000u) {
        last_rtc_poll_ms = ms;
        refresh_rtc_day();
    }
    bool dirty = false;
    bool refresh_pomo_ui = false;
    unsigned ev = POMO_EVT_NONE;
    if (log_mutex) xSemaphoreTake(log_mutex, portMAX_DELAY);
    ev = pomo_tick(&pomo, ms, &practice_log);
    if (ev & POMO_EVT_LOG_DIRTY) dirty = true;
    if (ev & POMO_EVT_DISPLAY) refresh_pomo_ui = true;

    // Auto-accumulate active practice time when Pomodoro focus is NOT already counting.
    if (actively_practicing() && !(pomo.view.running && pomo.view.phase == POMO_FOCUS)) {
        uint32_t dt = ms - last_auto_tick_ms;
        if (dt <= 5000u && (ms - last_activity_ms) <= 180000u) {
            auto_accum_ms += dt;
            if (auto_accum_ms >= 60000u) {
                uint32_t secs = (auto_accum_ms / 1000u);
                auto_accum_ms %= 1000u;
                if (practice_log_add_seconds(&practice_log, secs)) {
                    dirty = true;
                }
            }
        }
    } else {
        auto_accum_ms = 0;
    }
    last_auto_tick_ms = ms;
    practice_log_t copy = practice_log;
    if (log_mutex) xSemaphoreGive(log_mutex);

    if (dirty) log_store_save(&copy);
    if (ev & POMO_EVT_FOCUS_DONE) audio_chime(true);
    else if (ev & POMO_EVT_BREAK_DONE) audio_chime(false);
    if (refresh_pomo_ui && (current_view == VIEW_POMO || current_view == VIEW_HEATMAP)) {
        send_view();
    }
}

static void sync_metronome(void)
{
    audio_metronome_set(&metro);
}

static void stop_metronome(void)
{
    if (metro.running) {
        metro.running = false;
        sync_metronome();
    }
}

static void clear_recording(void)
{
    flow_free(capture);
    flow_free(report);
    capture = report = NULL;
    cursor = record_id = 0;
    drill = false;
    take = 0;
}

static void close_lesson(void)
{
    stop_metronome();
    clear_recording();
    guide = (guide_t){0};
    browser = (browse_t){0};
    jump_pos = 0;
    metro_has_song = false;
    paused = needs_refresh = false;
    lesson_message = NULL;
    free(lesson);
    lesson = NULL;
}

static void send_view(void)
{
    practice_log_t snap;
    log_snapshot(&snap);
    panel_view_t view = {
        .generation = generation, .kind = current_view, .page = page, .all = show_all,
        .visible = picker.visible, .total = picker.count, .reason = reason,
        .live = latest, .auto_open = auto_open, .relay = relay_state(),
        .metro = metro, .metro_has_song = metro_has_song,
        .pomo = pomo.view, .heatmap = heatmap_view_from_log(&snap),
    };
    if (current_view == VIEW_FLOW || current_view == VIEW_MATCHING ||
        current_view == VIEW_REPORT || current_view == VIEW_ISSUE) {
        view.scores[0] = lesson->score;
        view.connected = state == READY;
        if (report) view.flow = flow_view(report, cursor);
    } else if (browsing() || current_view == VIEW_JUMP) {
        view.scores[0] = lesson->score;
        view.browse = browser.view;
        view.jump = browse_jump_at(&browser, jump_pos);
        view.connected = state == READY;
    } else if (current_view == VIEW_METRONOME) {
        if (metro_has_song && lesson) view.scores[0] = lesson->score;
        view.connected = state == READY;
    } else if (current_view == VIEW_MIDI_MON) {
        view.mon = midi_mon;
        view.connected = state == READY;
    } else if (guiding() || current_view == VIEW_LESSON || current_view == VIEW_FINISHED) {
        view.guide = guide.view;
        view.scores[0] = lesson->score;
        view.connected = state == READY;
        view.paused = paused;
        view.drill = drill;
        view.reason = lesson_message;
    } else if (current_view == VIEW_TRANSFER) {
        view.transfer = network;
    } else if (current_view == VIEW_LESSON_ERROR) {
        view.reason = lesson_message;
    } else if (current_view == VIEW_CATALOG) {
        view.page = catalog_page;
        view.visible = library.count;
        view.catalog_status = library.status;
        view.skipped = library.skipped;
        view.truncated = library.truncated;
        for (unsigned row = 0; row < ROWS; ++row) {
            unsigned i = catalog_page * ROWS + row;
            if (i < library.count) view.scores[row] = library.entries[i].score;
        }
    } else if (current_view == VIEW_LIST) {
        for (unsigned row = 0; row < ROWS; ++row) {
            const device_t *d = picker_select(&picker, page * ROWS + row + 1);
            if (d) view.row[row] = *d;
        }
    } else {
        view.row[0] = selected;
    }
    displayed_relay = view.relay;
    xQueueOverwrite(views, &view);
}

// Only changes that alter visible pixels should schedule a refresh.
static live_snapshot_t visible_notes(void)
{
    live_snapshot_t visible = latest;
    if (current_view == VIEW_PLAIN) {
        visible.sustain = false;
        visible.total = visible.count;
    } else if (visible.total > visible.count) {
        visible.sustain = false; // the total replaces the pedal label
    }
    return visible;
}

static bool sharing(void)
{
    return current_view == VIEW_TRANSFER_START || current_view == VIEW_TRANSFER;
}

static void cancel_transfer(void)
{
    card_request_t cancel = {.cancel = true};
    xQueueOverwrite(card_requests, &cancel);
    network = (transfer_info_t){0};
    transfer_id = 0;
}

static void present(view_kind_t kind)
{
    if (sharing() && kind != VIEW_TRANSFER) cancel_transfer();
    // A layout change invalidates old taps. A new chord leaves hit targets intact.
    ++generation;
    current_view = kind;
    if (guiding()) {
        last_guide_draw = esp_timer_get_time() / 1000;
        needs_refresh = false;
    } else {
        take = 0;
    }
    if (kind == VIEW_STAFF || kind == VIEW_PLAIN || kind == VIEW_READY) {
        live_snapshot_t visible = visible_notes();
        live_refresh_reset(&refresh, &visible, esp_timer_get_time() / 1000);
    }
    send_view();
}

static void display_task(void *arg)
{
    static DMA_ATTR uint8_t pixels[PANEL_BYTES];
    panel_view_t view;
    esp_err_t rc = board_display_init();
    if (rc != ESP_OK) {
        ESP_LOGE(TAG, "Display initialization: %s", esp_err_to_name(rc));
        vTaskDelete(NULL);
        return;
    }
    rc = board_touch_init();
    bool touch_ok = rc == ESP_OK;
    if (!touch_ok) ESP_LOGE(TAG, "Touch initialization: %s", esp_err_to_name(rc));
    for (;;) {
        if (xQueueReceive(views, &view, portMAX_DELAY) != pdTRUE) continue;
        for (;;) {
            if (!touch_ok) view.kind = VIEW_TOUCH_ERROR;
            panel_render(&view, pixels);
            rc = board_present(pixels);
            if (rc == ESP_OK) break;
            ESP_LOGE(TAG, "Display refresh: %s", esp_err_to_name(rc));
            // Retry even a static menu. Prefer any newer view queued during backoff.
            vTaskDelay(pdMS_TO_TICKS(1500));
            xQueueReceive(views, &view, 0);
        }
        if (touch_ok) xQueueOverwrite(displayed, &view);
    }
}

// Keep polling the visible page even while the e-paper controller is busy.
// Its generation will no longer match the host if navigation is in progress.
static void touch_task(void *arg)
{
    panel_view_t view = {0};
    touch_gate_t gate = {0};
    bool active = false;
    for (;;) {
        board_poll_power();
        if (xQueueReceive(displayed, &view, pdMS_TO_TICKS(30)) == pdTRUE) active = true;
        if (!active) continue;
        unsigned x = 0, y = 0;
        int contact = board_touch_read(&x, &y);
        int action = panel_contact(&gate, &view, contact, x, y);
        if (action != ACT_NONE) {
            panel_input_t tap = {.generation = view.generation, .action = action};
            xQueueSend(inputs, &tap, 0);
        }
    }
}

#ifdef CONFIG_PIANO_SERIAL_DEBUG
static void log_event(const midi_event_t *event, void *context)
{
    char line[96];
    midi_format(line, sizeof(line), event);
    const notification_t *packet = context;
    printf("rx=%" PRIu32 " %s\n", packet->rx_ms, line);
}
#endif

static void midi_task(void *arg)
{
    static live_notes_t notes;
    static attacks_t attacks;
    notification_t packet;
    uint32_t session = 0, last = 0;
    midi_handler_t debug = NULL;
#ifdef CONFIG_PIANO_SERIAL_DEBUG
    debug = log_event;
#endif
    for (;;) {
        if (xQueueReceive(packets, &packet, portMAX_DELAY) != pdTRUE) continue;
        if (packet.finish) {
            // The marker follows all notifications already received by the BLE host.
            key_press_t end = {.take = packet.take, .pitch = END_OF_TAKE};
            if (xQueueSend(presses, &end, 0) != pdTRUE) xQueueOverwrite(input_errors, &packet.take);
            continue;
        }
        if (session != packet.connection || last + 1 != packet.sequence) live_notes_reset(&notes);
        last = packet.sequence;
        session = packet.connection;
#ifdef CONFIG_PIANO_DUMP_RAW
        ESP_LOG_BUFFER_HEX("BLE MIDI", packet.data, packet.len);
#endif
        bool valid = keys_decode(&notes, &attacks, packet.data, packet.len, debug, &packet);
        if (!valid) ESP_LOGW(TAG, "Malformed BLE MIDI notification (%u bytes)", packet.len);
        if (packet.take) {
            // Single producer. Either enqueue the whole chord or signal input loss.
            if (!valid || uxQueueSpacesAvailable(presses) < attacks.count) {
                xQueueOverwrite(input_errors, &packet.take);
            } else {
                for (unsigned i = 0; i < attacks.count; ++i) {
                    key_press_t hit = keys_press(&attacks, i, packet.take, packet.rx_ms);
                    xQueueSend(presses, &hit, 0);
                }
            }
        }
        note_update_t update = {.connection = session, .group = live_notes_snapshot(&notes)};
        xQueueOverwrite(updates, &update);
        mon_update_t mon_pkt = {.connection = session};
        midi_mon_decode_entry(&mon_pkt.entry, packet.data, packet.len, packet.rx_ms);
        (void)xQueueSend(mon_packets, &mon_pkt, 0);
    }
}

static void enqueue_packet(struct os_mbuf *om)
{
    // The mbuf chain belongs to NimBLE and expires on return from this callback.
    static uint32_t sequence;
    notification_t packet = {
        .connection = connection, .sequence = ++sequence, .len = OS_MBUF_PKTLEN(om),
        .take = take, .rx_ms = esp_timer_get_time() / 1000,
    };
    if (packet.len > sizeof(packet.data) ||
        os_mbuf_copydata(om, 0, packet.len, packet.data) != 0) {
        if (take) xQueueOverwrite(input_errors, &take);
        ESP_LOGW(TAG, "Invalid notification length: %u", packet.len);
        return;
    }
    if (xQueueSend(packets, &packet, 0) != pdTRUE) {
        if (take) xQueueOverwrite(input_errors, &take);
        ESP_LOGW(TAG, "MIDI queue full, dropped one notification");
    }
    // Fan out the complete, ordered notification, not just practice attacks.
    // The local queue owns its copy even if the computer cannot keep up.
    relay_forward(packet.data, packet.len);
}

static void clear_peer(void)
{
    memset(&piano, 0, sizeof(piano));
    piano.conn = BLE_HS_CONN_HANDLE_NONE;
}

static void start_scan(bool reconnect)
{
    stop_metronome();
    if (current_view == VIEW_FLOW || current_view == VIEW_MATCHING) {
        clear_recording();
        lesson_message = "连弹中断 请重新弹";
    }
    if (guiding() || (lesson && paused)) {
        guide_interrupt(&guide);
        paused = true;
        lesson_message = "连接中断 请重弹本组";
    }
    memset(&picker, 0, sizeof(picker));
    rejoin = reconnect;
    page = instrument_count = 0;
    show_all = false;
    state = SCANNING;
    present(rejoin ? VIEW_REJOIN : VIEW_SCAN);
    const struct ble_gap_disc_params params = {.passive = 0, .filter_duplicates = 1};
    int rc = ble_gap_disc(own_addr_type, 6000, &params, gap_event, NULL);
    if (rc) {
        state = FAILED;
        selected = (device_t){.name = "扫描失败"};
        reason = "请重新扫描";
        present(VIEW_ERROR);
    }
}

static void observe(const struct ble_gap_disc_desc *disc)
{
    const bool connectable = disc->event_type == BLE_HCI_ADV_RPT_EVTYPE_ADV_IND;
    if (state != SCANNING ||
        (!connectable && disc->event_type != BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP)) {
        return;
    }
    struct ble_hs_adv_fields adv;
    if (ble_hs_adv_parse_fields(&adv, disc->data, disc->length_data)) {
        // An unsupported AD field should not obscure a valid scan response.
        memset(&adv, 0, sizeof(adv));
    }
    bool midi = adv.svc_data_uuid128_len >= sizeof(midi_service.value) &&
                memcmp(adv.svc_data_uuid128, midi_service.value, sizeof(midi_service.value)) == 0;
    for (unsigned i = 0; i < adv.num_uuids128 && !midi; ++i) {
        midi = ble_uuid_cmp(&adv.uuids128[i].u, &midi_service.u) == 0;
    }
    device_id_t id = {.type = disc->addr.type};
    memcpy(id.bytes, disc->addr.val, sizeof(id.bytes));
    picker_observe(&picker, id, disc->rssi, connectable, midi,
                   adv.name, adv.name_len, adv.name_is_complete);
}

static void connect_device(const device_t *d)
{
    selected = *d;
    reason = "请检查乐器蓝牙";
    ble_addr_t addr = {.type = d->id.type};
    memcpy(addr.val, d->id.bytes, sizeof(addr.val));
    state = CONNECTING;
    present(VIEW_CONNECT);
    int rc = ble_gap_connect(own_addr_type, &addr, 10000, &midi_connection, gap_event, NULL);
    if (rc) {
        ESP_LOGW(TAG, "Connect request failed (%d)", rc);
        state = FAILED;
        present(VIEW_ERROR);
    }
}

static void scan_complete(void)
{
    picker_finish(&picker);
    instrument_count = picker.visible;
    state = CHOOSING;
    if (rejoin) {
        rejoin = false;
        const device_t *same = picker_find(&picker, selected.id);
        if (same) {
            connect_device(same);
            return;
        }
    }
    present(VIEW_LIST);
}

static void disconnected(void)
{
    relay_stop(now_ms());
    bool rescan = state == SWITCHING;
    bool reconnect = state == READY;
    clear_peer();
    if (reconnect && (current_view == VIEW_REPORT || current_view == VIEW_ISSUE ||
                      current_view == VIEW_MATCHING || browsing() ||
                      current_view == VIEW_JUMP || current_view == VIEW_METRONOME ||
                      current_view == VIEW_POMO || current_view == VIEW_HEATMAP ||
                      current_view == VIEW_MIDI_MON)) {
        // Offline score viewing, metronome and completed reviews continue without the piano.
        state = CHOOSING;
        memset(&picker, 0, sizeof(picker));
        page = 0;
        present(current_view);
    } else if (rescan || reconnect) {
        start_scan(reconnect);
    } else {
        state = FAILED;
        present(VIEW_ERROR);
    }
}

static void stop_connection(bool rescan)
{
    relay_stop(now_ms());
    state = rescan ? SWITCHING : REJECTED;
    if (rescan) {
        present(VIEW_CLOSING);
    }
    int rc = ble_gap_terminate(piano.conn, BLE_ERR_REM_USER_CONN_TERM);
    if (rc == BLE_HS_ENOTCONN) {
        disconnected();
    } else if (rc && rc != BLE_HS_EALREADY) {
        state = REJECTED;
        reason = "断开失败，请重试";
        present(VIEW_ERROR);
    }
}

static void disconnect_bad_peer(const char *step, int status)
{
    ESP_LOGW(TAG, "%s failed (status=%d), disconnecting", step, status);
    stop_connection(false);
}

static void request_card(unsigned number)
{
    present(number ? VIEW_OPENING : VIEW_READING);
    card_request_t request = {.generation = generation, .number = number};
    xQueueOverwrite(card_requests, &request);
}

static void receive_card(const card_result_t *result)
{
    if (result->share != SHARE_NONE) {
        if (!sharing() || result->generation != transfer_id) return;
        if (result->share == SHARE_READY) {
            network = result->network;
            present(VIEW_TRANSFER);
        } else if (result->share == SHARE_EXPIRED) {
            catalog_page = 0;
            request_card(0);
        } else {
            reason = result->status == LESSON_IO_ERROR || library.status == CATALOG_IO_ERROR ?
                     "请检查 SD 卡" : "请稍后重试";
            present(VIEW_TRANSFER_ERROR);
        }
        return;
    }
    if (result->generation != generation || (current_view != VIEW_READING && current_view != VIEW_OPENING)) {
        free(result->song);
        return;
    }
    if (current_view == VIEW_READING) {
        present(VIEW_CATALOG);
    } else if (result->song) {
        close_lesson();
        lesson = result->song;
        guide_begin(&guide, lesson);
        browse_begin(&browser, lesson);
        metro_init(&metro, lesson->score.bpm, lesson->steps[0].beats, lesson->steps[0].unit);
        metro_has_song = true;
        auto_open = false;
        present(VIEW_LESSON);
    } else {
        lesson_message = result->status == LESSON_CHANGED ? "曲谱有变化 请重读" :
                         result->status == LESSON_NO_MEMORY ? "内存不足 请缩短曲谱" : "请检查 SD 卡";
        present(VIEW_LESSON_ERROR);
    }
}

static void open_metronome(view_kind_t back, bool with_song)
{
    metro_return = back;
    if (with_song && lesson) {
        if (!metro_has_song) {
            const score_step_t *step = back == VIEW_BROWSE ? &browser.view.target : &lesson->steps[0];
            stop_metronome();
            metro_init(&metro, lesson->score.bpm, step->beats, step->unit);
            metro_has_song = true;
        }
    } else {
        if (metro_has_song || !metro.bpm) {
            stop_metronome();
            metro_init(&metro, METRO_DEFAULT_BPM, 4, 4);
        }
        metro_has_song = false;
    }
    present(VIEW_METRONOME);
}

static void start_guide(bool restart)
{
    stop_metronome();
    if (restart) {
        if (drill) guide_measure(&guide, lesson, flow_view(report, cursor).issue.group);
        else guide_begin(&guide, lesson);
    }
    paused = false;
    lesson_message = NULL;
    present(VIEW_GUIDE);
    take = generation; // stays constant across redraws and notation-only toggles
}

static void pause_guide(const char *message)
{
    if (message) guide_interrupt(&guide);
    lesson_message = message;
    paused = true;
    take = 0;
    present(VIEW_LESSON);
}

// The worker has its own copy of the score. It never dereferences the host's
// lesson or mutates the screen, even if a Bluetooth reset interrupts comparison.
static void compare_task(void *arg)
{
    flow_job_t job;
    for (;;) {
        if (xQueueReceive(compare_requests, &job, portMAX_DELAY) != pdTRUE) continue;
        job.status = flow_compare(job.recording);
        xQueueSend(compare_results, &job, portMAX_DELAY);
    }
}

static void return_to_lesson(const char *message)
{
    clear_recording();
    guide_begin(&guide, lesson);
    paused = false;
    lesson_message = message;
    present(VIEW_LESSON);
}

static const char *flow_error(flow_status_t status)
{
    if (status == FLOW_EMPTY) return "未收到按键 请再试";
    if (status == FLOW_TOO_LONG) return "连弹过长 请分段";
    return "内存不足 请缩短曲谱";
}

static void start_flow(void)
{
    stop_metronome();
    clear_recording();
    guide_begin(&guide, lesson);
    paused = false;
    lesson_message = NULL;
    flow_status_t status = flow_begin(lesson, &capture);
    if (status != FLOW_OK) {
        return_to_lesson(flow_error(status));
        return;
    }
    present(VIEW_FLOW);
    record_id = take = generation;
}

static void finish_flow(void)
{
    // Stop tagging new packets immediately. Wait for a FIFO marker before
    // grading so the last chord cannot be mistaken for a missing note.
    notification_t end = {.take = record_id, .finish = true};
    take = 0;
    if (xQueueSend(packets, &end, 0) != pdTRUE) {
        return_to_lesson("输入中断 请重新弹");
        return;
    }
    finish_deadline = esp_timer_get_time() / 1000 + 3000;
    present(VIEW_MATCHING);
}

static void input_loss(void)
{
    uint32_t lost;
    if (xQueueReceive(input_errors, &lost, 0) != pdTRUE) return;
    if (capture && record_id == lost) return_to_lesson("输入中断 请重新弹");
    else if (take && lost == take && guiding()) pause_guide("输入中断 请重弹本组");
}

static void poll_recording(void)
{
    flow_job_t result;
    if (xQueueReceive(compare_results, &result, 0) == pdTRUE) {
        if (result.id != record_id || current_view != VIEW_MATCHING) {
            flow_free(result.recording);
        } else if (result.status != FLOW_OK) {
            flow_free(result.recording);
            return_to_lesson(flow_error(result.status));
        } else {
            report = result.recording;
            record_id = 0;
            present(VIEW_REPORT);
        }
    }
    if (capture && current_view == VIEW_MATCHING && esp_timer_get_time()/1000 >= finish_deadline) {
        return_to_lesson("输入中断 请重新弹");
    }
}

static void poll_keys(void)
{
    input_loss();
    // Bound each drain so a flood of notifications cannot occupy the BLE host indefinitely.
    key_press_t key;
    unsigned count = uxQueueMessagesWaiting(presses);
    while (count-- && xQueueReceive(presses, &key, 0) == pdTRUE) {
        note_activity();
        if (capture && key.take == record_id) {
            if (key.pitch == END_OF_TAKE) {
                input_loss(); // the decoder may have reported a loss just before this marker
                if (!capture || current_view != VIEW_MATCHING) continue;
                flow_job_t job = {.recording = capture, .id = record_id};
                if (xQueueSend(compare_requests, &job, 0) == pdTRUE) capture = NULL;
                else return_to_lesson("请稍后再试");
            } else {
                flow_status_t rc = flow_press(capture, key.pitch, key.ms);
                if (rc != FLOW_OK) return_to_lesson(flow_error(rc));
            }
            continue;
        }
        if (!take || key.take != take || !guiding()) continue;
        if (guide_press_at(&guide, key.pitch, key.ms)) needs_refresh = true;
        if (guide.view.index == guide.view.total) {
            take = 0;
            needs_refresh = false;
            present(VIEW_FINISHED);
        }
    }
    poll_recording();
    int64_t now = esp_timer_get_time() / 1000;
    if (guiding() && needs_refresh && now - last_guide_draw >= 500) {
        last_guide_draw = now;
        needs_refresh = false;
        send_view();
    }
}

static void handle_input(const panel_input_t *in)
{
    if (in->generation != generation) {
        return;
    }
    note_activity();
    int cmd = in->action;
    if (cmd == ACT_RELAY_TOGGLE && state == READY &&
        (current_view == VIEW_READY || current_view == VIEW_MIDI_MON)) {
        if (relay_state() == RELAY_OFF || relay_state() == RELAY_ERROR) {
            relay_start(own_addr_type, now_ms());
        } else {
            relay_stop(now_ms());
        }
        present(current_view);
    } else if (cmd == ACT_MIDI_MON && (current_view == VIEW_READY ||
                                (current_view == VIEW_LESSON && !paused))) {
        mon_return = current_view;
        auto_open = false;
        mon_dirty = false;
        last_mon_draw = esp_timer_get_time() / 1000;
        present(VIEW_MIDI_MON);
    } else if (current_view == VIEW_MIDI_MON) {
        if (cmd == ACT_BACK) {
            mon_dirty = false;
            view_kind_t back = (state == READY || mon_return != VIEW_READY) ? mon_return : VIEW_LIST;
            present(back);
        } else if (cmd == ACT_MON_PAUSE) {
            midi_mon_toggle_pause(&midi_mon);
            mon_dirty = false;
            last_mon_draw = esp_timer_get_time() / 1000;
            present(VIEW_MIDI_MON);
        } else if (cmd == ACT_MON_CLEAR) {
            midi_mon_reset(&midi_mon);
            mon_dirty = false;
            last_mon_draw = esp_timer_get_time() / 1000;
            present(VIEW_MIDI_MON);
        }
    } else if (cmd == ACT_POMO && (current_view == VIEW_LIST || current_view == VIEW_READY ||
                            (current_view == VIEW_LESSON && !paused))) {
        pomo_return = current_view;
        present(VIEW_POMO);
    } else if (current_view == VIEW_HEATMAP) {
        if (cmd == ACT_BACK) present(VIEW_POMO);
    } else if (current_view == VIEW_POMO) {
        if (cmd == ACT_BACK) {
            present(pomo_return);
        } else if (cmd == ACT_HEATMAP) {
            refresh_rtc_day();
            present(VIEW_HEATMAP);
        } else if (cmd == ACT_POMO_TOGGLE) {
            pomo_toggle(&pomo, now_ms());
            present(VIEW_POMO);
        } else if (cmd == ACT_POMO_STOP) {
            pomo_stop(&pomo);
            present(VIEW_POMO);
        } else if (cmd == ACT_STEP_M5 || cmd == ACT_STEP_P5) {
            pomo_adjust_focus(&pomo, cmd == ACT_STEP_M5 ? -5 : 5);
            present(VIEW_POMO);
        }
    } else if (cmd == ACT_TRANSFER && (current_view == VIEW_CATALOG || current_view == VIEW_TRANSFER_ERROR)) {
        stop_metronome();
        catalog_page = 0;
        present(VIEW_TRANSFER_START);
        transfer_id = generation;
        card_request_t request = {.generation = generation, .share = true};
        xQueueOverwrite(card_requests, &request);
    } else if (current_view == VIEW_METRONOME) {
        if (cmd == ACT_BACK) {
            if (metro_return == VIEW_LIST) stop_metronome();
            present(metro_return);
        } else if (cmd == ACT_METRO_TOGGLE) {
            metro.running = !metro.running;
            sync_metronome();
            present(VIEW_METRONOME);
        } else if (cmd == ACT_METRO_METER) {
            metro_cycle_meter(&metro);
            if (metro.running) sync_metronome();
            present(VIEW_METRONOME);
        } else if (cmd == ACT_STEP_M5 || cmd == ACT_STEP_M1 ||
                   cmd == ACT_STEP_P1 || cmd == ACT_STEP_P5) {
            int delta = cmd == ACT_STEP_M5 ? -5 : cmd == ACT_STEP_M1 ? -1 :
                        cmd == ACT_STEP_P1 ? 1 : 5;
            metro_adjust_bpm(&metro, delta);
            if (metro.running) sync_metronome();
            present(VIEW_METRONOME);
        }
    } else if (current_view == VIEW_JUMP) {
        if (cmd == ACT_BACK) {
            present(VIEW_BROWSE);
        } else if (cmd == ACT_CONFIRM) {
            browse_jump_apply(&browser, jump_pos);
            present(VIEW_BROWSE);
        } else if (cmd == ACT_STEP_M5 || cmd == ACT_STEP_M1 ||
                   cmd == ACT_STEP_P1 || cmd == ACT_STEP_P5) {
            int delta = cmd == ACT_STEP_M5 ? -5 : cmd == ACT_STEP_M1 ? -1 :
                        cmd == ACT_STEP_P1 ? 1 : 5;
            jump_pos = browse_jump_step(&browser, jump_pos, delta).pos;
            present(VIEW_JUMP);
        }
    } else if (browsing()) {
        if (cmd == ACT_BACK) {
            present(VIEW_LESSON);
        } else if (cmd == ACT_METRONOME) {
            open_metronome(VIEW_BROWSE, true);
        } else if (cmd == ACT_JUMP) {
            jump_pos = browser.view.measure_pos;
            present(VIEW_JUMP);
        } else if (cmd == ACT_PLAIN) {
            present(current_view == VIEW_BROWSE ? VIEW_BROWSE_PLAIN : VIEW_BROWSE);
        } else if (cmd == ACT_OCTAVES) {
            browse_toggle_octaves(&browser);
            present(current_view);
        } else if (cmd == ACT_PREV || cmd == ACT_NEXT) {
            if (browse_step(&browser, cmd == ACT_NEXT ? 1 : -1)) {
                present(current_view);
            }
        }
    } else if (sharing() || current_view == VIEW_TRANSFER_ERROR) {
        if (cmd == ACT_BACK) request_card(0);
    } else if (cmd == ACT_CATALOG && (current_view == VIEW_LIST || current_view == VIEW_READY ||
                               current_view == VIEW_CATALOG || current_view == VIEW_LESSON_ERROR)) {
        close_lesson();
        catalog_page = 0;
        request_card(0);
    } else if (current_view == VIEW_OPENING || current_view == VIEW_LESSON_ERROR) {
        if (cmd == ACT_BACK) present(VIEW_CATALOG);
    } else if (current_view == VIEW_FLOW) {
        if (cmd == ACT_END) finish_flow();
        else if (cmd == ACT_BACK) return_to_lesson(NULL);
    } else if (current_view == VIEW_REPORT || current_view == VIEW_ISSUE) {
        if (cmd == ACT_CHOOSE_DEVICE && state == CHOOSING) {
            start_scan(false);
        } else if (current_view == VIEW_REPORT) {
            if (cmd == ACT_BACK) return_to_lesson(NULL);
            else if (cmd == ACT_FLOW && state == READY) start_flow();
            else if (cmd == ACT_DETAILS && flow_view(report, cursor).has_issue) present(VIEW_ISSUE);
        } else if (cmd == ACT_BACK) {
            present(VIEW_REPORT);
        } else if (cmd == ACT_DRILL && state == READY) {
            drill = true;
            start_guide(true);
        } else if (cmd == ACT_NEXT || cmd == ACT_PREV) {
            flow_summary_t s = flow_view(report, cursor).summary;
            unsigned count = s.wrong + s.missing + s.extra;
            cursor = (cursor + (cmd == ACT_NEXT ? 1 : count-1)) % count;
            present(VIEW_ISSUE);
        }
    } else if (current_view == VIEW_LESSON || current_view == VIEW_FINISHED) {
        if (cmd == ACT_BACK && drill) {
            drill = paused = false;
            lesson_message = NULL;
            guide_begin(&guide, lesson);
            present(VIEW_ISSUE);
        } else if (cmd == ACT_BACK) {
            close_lesson();
            present(VIEW_CATALOG);
        } else if (cmd == ACT_CHOOSE_DEVICE && state == CHOOSING) {
            stop_metronome();
            if (picker.visible) present(VIEW_LIST);
            else start_scan(false);
        } else if (cmd == ACT_BROWSE && current_view == VIEW_LESSON && !paused && lesson) {
            present(VIEW_BROWSE);
        } else if (cmd == ACT_METRONOME && current_view == VIEW_LESSON && !paused && lesson) {
            open_metronome(VIEW_LESSON, true);
        } else if (state == READY && cmd == ACT_FLOW && !paused && !drill) {
            start_flow();
        } else if (state == READY && (cmd == ACT_RESTART || cmd == ACT_START)) {
            start_guide(cmd == ACT_RESTART);
        }
    } else if (guiding()) {
        if (cmd == ACT_BACK) pause_guide(NULL);
        else if (cmd == ACT_OCTAVES) {
            guide_toggle_octaves(&guide);
            present(current_view);
        } else if (cmd == ACT_PLAIN) {
            present(current_view == VIEW_GUIDE ? VIEW_GUIDE_PLAIN : VIEW_GUIDE);
        }
    } else if (current_view == VIEW_CATALOG || current_view == VIEW_READING) {
        if (cmd == ACT_BACK) {
            // A note played while browsing must not immediately reopen practice.
            if (state == READY && latest.count) auto_open = false;
            present(state == READY ? VIEW_READY : VIEW_LIST);
        } else if (current_view == VIEW_CATALOG && cmd > 0 && (unsigned)cmd <= library.count &&
                   ((unsigned)cmd - 1)/ROWS == catalog_page) {
            request_card(cmd);
        } else if (current_view == VIEW_CATALOG && cmd == ACT_NEXT && library.count > ROWS) {
            catalog_page = (catalog_page + 1) % ((library.count + ROWS - 1) / ROWS);
            present(VIEW_CATALOG);
        }
    } else if (cmd == ACT_PRACTICE && state == READY && current_view == VIEW_READY) {
        stop_metronome();
        auto_open = false;
        present(VIEW_STAFF);
    } else if (cmd == ACT_PLAIN && state == READY) {
        present(current_view == VIEW_PLAIN ? VIEW_STAFF : VIEW_PLAIN);
    } else if (cmd == ACT_BACK && state == READY) {
        auto_open = false;
        present(VIEW_READY);
    } else if (cmd == ACT_SCAN) {
        if (state == SCANNING) {
            rejoin = false;
            present(VIEW_SCAN);
        } else if (state == CHOOSING || state == FAILED) {
            start_scan(false);
        } else if (state == CONNECTING) {
            state = SWITCHING;
            present(VIEW_CLOSING);
            // If connection wins the race, the CONNECT callback closes it.
            int rc = ble_gap_conn_cancel();
            if (rc && rc != BLE_HS_EALREADY) {
                ESP_LOGW(TAG, "Cancel pending (%d)", rc);
            }
        } else if (state != SWITCHING) {
            stop_connection(true);
        }
    } else if (cmd == ACT_BACK && state == FAILED) {
        state = CHOOSING;
        present(VIEW_LIST);
    } else if (state == CHOOSING) {
        if (cmd == ACT_METRONOME && current_view == VIEW_LIST) {
            open_metronome(VIEW_LIST, false);
        } else if (cmd == ACT_FILTER) {
            show_all = !show_all;
            picker.visible = show_all ? picker.count : instrument_count;
            page = 0;
            present(VIEW_LIST);
        } else if (cmd == ACT_NEXT && picker.visible > ROWS) {
            page = (page + 1) % ((picker.visible + ROWS - 1) / ROWS);
            present(VIEW_LIST);
        } else if (cmd > 0) {
            const device_t *d = picker_select(&picker, cmd);
            if (d && ((unsigned)cmd - 1) / ROWS == page) {
                connect_device(d);
            }
        }
    }
}

static void poll_input(struct ble_npl_event *event)
{
    relay_poll(now_ms());
    if ((current_view == VIEW_READY || current_view == VIEW_MIDI_MON) &&
        displayed_relay != relay_state()) {
        // Invalidate old cancel/stop taps before the button can start a new session.
        present(current_view);
    }
    panel_input_t in;
    while (xQueueReceive(inputs, &in, 0) == pdTRUE) {
        handle_input(&in);
    }
    card_result_t completed;
    if (xQueueReceive(card_results, &completed, 0) == pdTRUE) receive_card(&completed);
    poll_keys();
    tick_practice_timers();
    note_update_t update;
    if (xQueueReceive(updates, &update, 0) == pdTRUE &&
        state == READY && update.connection == connection) {
        latest = update.group;
        if (latest.count) note_activity();
    }
    mon_update_t mon_pkt;
    unsigned mon_count = uxQueueMessagesWaiting(mon_packets);
    while (mon_count-- && xQueueReceive(mon_packets, &mon_pkt, 0) == pdTRUE) {
        if (state == READY && mon_pkt.connection == connection) {
            note_activity();
            if (!midi_mon.paused) {
                midi_mon_push_entry(&midi_mon, &mon_pkt.entry);
                if (current_view == VIEW_MIDI_MON) mon_dirty = true;
            }
        }
    }
    if (current_view == VIEW_MIDI_MON && mon_dirty) {
        int64_t now = esp_timer_get_time() / 1000;
        if (now - last_mon_draw >= 350) {
            last_mon_draw = now;
            mon_dirty = false;
            send_view();
        }
    }
    if (state == READY && (current_view == VIEW_STAFF || current_view == VIEW_PLAIN ||
                           (current_view == VIEW_READY && auto_open && latest.count &&
                            relay_state() != RELAY_WAITING && relay_state() != RELAY_PAIRING))) {
        live_snapshot_t visible = visible_notes();
        if (live_refresh_due(&refresh, &visible, esp_timer_get_time() / 1000)) {
            if (current_view == VIEW_READY) {
                auto_open = false;
                present(VIEW_STAFF);
            } else {
                send_view();
            }
        }
    }
    int rc = ble_npl_callout_reset(&input_timer, ble_npl_time_ms_to_ticks32(40));
    if (rc) {
        ESP_LOGE(TAG, "Input timer failed: %d", rc);
    }
}

static int subscribed(uint16_t conn, const struct ble_gatt_error *error,
                      struct ble_gatt_attr *attr, void *arg)
{
    if (state != DISCOVERING || conn != piano.conn) {
        return 0;
    }
    if (error->status) {
        reason = "订阅失败，请重新连接";
        disconnect_bad_peer("CCCD write", error->status);
    } else {
        ++connection;
        latest = (live_snapshot_t){0};
        auto_open = !lesson;
        state = READY;
        if (report && !drill) present(VIEW_REPORT);
        else if (lesson && guide.view.index == guide.view.total) present(VIEW_FINISHED);
        else present(lesson ? VIEW_LESSON : VIEW_READY);
    }
    return 0;
}

static int descriptor_found(uint16_t conn, const struct ble_gatt_error *error,
                            uint16_t value_handle, const struct ble_gatt_dsc *dsc, void *arg)
{
    if (state != DISCOVERING || conn != piano.conn) {
        return 0;
    }
    if (error->status == 0) {
        if (value_handle == piano.value &&
            ble_uuid_cmp(&dsc->uuid.u, BLE_UUID16_DECLARE(BLE_GATT_DSC_CLT_CFG_UUID16)) == 0) {
            piano.cccd = dsc->handle;
        }
    } else if (error->status == BLE_HS_EDONE && piano.cccd) {
        const uint8_t notify[] = {1, 0};
        int rc = ble_gattc_write_flat(conn, piano.cccd, notify, sizeof(notify), subscribed, NULL);
        if (rc) {
            disconnect_bad_peer("Enable notifications", rc);
        }
    } else {
        disconnect_bad_peer("MIDI CCCD discovery", error->status);
    }
    return 0;
}

static int characteristic_found(uint16_t conn, const struct ble_gatt_error *error,
                                const struct ble_gatt_chr *chr, void *arg)
{
    if (state != DISCOVERING || conn != piano.conn) {
        return 0;
    }
    if (error->status == 0) {
        if (!piano.value && ble_uuid_cmp(&chr->uuid.u, &midi_io.u) == 0 &&
            (chr->properties & BLE_GATT_CHR_PROP_NOTIFY)) {
            piano.value = chr->val_handle;
        } else if (piano.value && chr->def_handle > piano.value && chr->def_handle <= piano.end) {
            // Stop before the next characteristic, never enable an unrelated CCCD.
            piano.end = chr->def_handle - 1;
        }
    } else if (error->status == BLE_HS_EDONE && piano.value && piano.value < piano.end) {
        // NimBLE starts searching immediately AFTER the supplied value handle.
        int rc = ble_gattc_disc_all_dscs(conn, piano.value, piano.end, descriptor_found, NULL);
        if (rc) {
            disconnect_bad_peer("Discover descriptors", rc);
        }
    } else {
        disconnect_bad_peer("MIDI I/O characteristic discovery", error->status);
    }
    return 0;
}

static void discover_characteristics(void)
{
    reason = "无法订阅 MIDI 消息";
    int rc = ble_gattc_disc_all_chrs(piano.conn, piano.start, piano.end,
                                     characteristic_found, NULL);
    if (rc) {
        disconnect_bad_peer("Discover characteristics", rc);
    }
}

static int service_found(uint16_t conn, const struct ble_gatt_error *error,
                         const struct ble_gatt_svc *svc, void *arg)
{
    if (state != DISCOVERING || conn != piano.conn) {
        return 0;
    }
    if (error->status == 0) {
        if (ble_uuid_cmp(&svc->uuid.u, &midi_service.u) == 0) {
            piano.start = svc->start_handle;
            piano.end = svc->end_handle;
        }
        return 0;
    }
    if (error->status == BLE_HS_EDONE && !piano.start) {
        reason = "此设备没有 MIDI 服务";
        stop_connection(false);
        return 0;
    }
    if (error->status != BLE_HS_EDONE) {
        disconnect_bad_peer("BLE MIDI service discovery", error->status);
        return 0;
    }

    struct ble_gap_conn_desc desc;
    int rc = ble_gap_conn_find(conn, &desc);
    if (rc) {
        disconnect_bad_peer("Connection lookup", rc);
    } else if (desc.sec_state.encrypted) {
        discover_characteristics();
    } else {
        reason = "蓝牙配对失败";
        piano.waiting_for_security = true;
        rc = ble_gap_security_initiate(conn);
        if (rc && rc != BLE_HS_EALREADY) {
            disconnect_bad_peer("Start encryption", rc);
        }
    }
    return 0;
}

static int gap_event(struct ble_gap_event *event, void *arg)
{
    switch (event->type) {
    case BLE_GAP_EVENT_DISC:
        observe(&event->disc);
        break;
    case BLE_GAP_EVENT_DISC_COMPLETE:
        if (state == SCANNING) {
            scan_complete();
        }
        break;
    case BLE_GAP_EVENT_CONNECT: {
        if (event->connect.status) {
            if (state != SWITCHING) {
                ESP_LOGW(TAG, "Connect failed: %d", event->connect.status);
            }
            disconnected();
            break;
        }
        clear_peer();
        piano.conn = event->connect.conn_handle;
        if (state == SWITCHING) {
            stop_connection(true);
            break;
        }
        state = DISCOVERING;
        int rc = ble_gattc_disc_all_svcs(piano.conn, service_found, NULL);
        if (rc) {
            disconnect_bad_peer("Discover services", rc);
        }
        break;
    }
    case BLE_GAP_EVENT_ENC_CHANGE:
        if (state == DISCOVERING && event->enc_change.conn_handle == piano.conn &&
            piano.waiting_for_security) {
            piano.waiting_for_security = false;
            struct ble_gap_conn_desc desc;
            if (event->enc_change.status || ble_gap_conn_find(piano.conn, &desc) ||
                !desc.sec_state.encrypted) {
                disconnect_bad_peer("Pairing/encryption", event->enc_change.status);
            } else {
                discover_characteristics();
            }
        }
        break;
    case BLE_GAP_EVENT_NOTIFY_RX:
        if (state == READY && event->notify_rx.conn_handle == piano.conn &&
            event->notify_rx.attr_handle == piano.value) {
            enqueue_packet(event->notify_rx.om);
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        if (event->disconnect.conn.conn_handle == piano.conn) {
            disconnected();
        }
        break;
    case BLE_GAP_EVENT_REPEAT_PAIRING:
        ESP_LOGW(TAG, "Peer requested pairing again. Check existing bonds.");
        return BLE_GAP_REPEAT_PAIRING_IGNORE;
    default:
        break;
    }
    return 0;
}

static void on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (!rc) {
        rc = ble_hs_id_infer_auto(0, &own_addr_type);
    }
    if (rc) {
        ESP_LOGE(TAG, "No local BLE address: %d", rc);
        return;
    }
    start_scan(false);
    poll_input(NULL);
}

static void on_reset(int reason)
{
    ESP_LOGW(TAG, "Bluetooth host reset: %d", reason);
    relay_reset();
    ble_npl_callout_stop(&input_timer);
    if (sharing()) cancel_transfer();
    clear_peer();
}

static void host_task(void *arg)
{
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void app_main(void)
{
    ESP_ERROR_CHECK(board_power_on());
    ESP_ERROR_CHECK(nvs_flash_init());
    log_mutex = xSemaphoreCreateMutex();
    log_store_load(&practice_log);
    pomo_init(&pomo);
    metro_init(&metro, METRO_DEFAULT_BPM, 4, 4);
    last_activity_ms = last_auto_tick_ms = now_ms();
    transfer_set_log_hooks((transfer_log_hooks_t){
        .snapshot = log_snapshot,
        .sync_time = log_sync_from_phone,
    });
    esp_err_t i2c_rc = board_i2c_init();
    if (i2c_rc != ESP_OK) {
        ESP_LOGW(TAG, "Shared I2C init: %s", esp_err_to_name(i2c_rc));
    } else {
        if (pcf_rtc_init() == ESP_OK) refresh_rtc_day();
        esp_err_t audio_rc = audio_init();
        if (audio_rc != ESP_OK) {
            ESP_LOGW(TAG, "Audio init: %s", esp_err_to_name(audio_rc));
        }
    }
    packets = xQueueCreate(24, sizeof(notification_t));
    views = xQueueCreate(1, sizeof(panel_view_t));
    inputs = xQueueCreate(6, sizeof(panel_input_t));
    displayed = xQueueCreate(1, sizeof(panel_view_t));
    updates = xQueueCreate(1, sizeof(note_update_t));
    mon_packets = xQueueCreate(16, sizeof(mon_update_t));
    card_requests = xQueueCreate(1, sizeof(card_request_t));
    card_results = xQueueCreate(1, sizeof(card_result_t));
    compare_requests = xQueueCreate(1, sizeof(flow_job_t));
    compare_results = xQueueCreate(1, sizeof(flow_job_t));
    presses = xQueueCreate(256, sizeof(key_press_t));
    input_errors = xQueueCreate(1, sizeof(uint32_t));
    if (!packets || !views || !inputs || !displayed || !updates || !mon_packets ||
        !card_requests || !card_results || !presses || !input_errors ||
        !compare_requests || !compare_results ||
        xTaskCreate(compare_task, "compare", 4096, NULL, 2, NULL) != pdPASS ||
        xTaskCreate(card_task, "sd_card", 8192, NULL, 2, NULL) != pdPASS ||
        xTaskCreate(touch_task, "touch", 4096, NULL, 3, NULL) != pdPASS ||
        xTaskCreate(midi_task, "midi", 4096, NULL, 4, NULL) != pdPASS ||
        xTaskCreate(display_task, "epaper", 6144, NULL, 3, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Unable to allocate queues or tasks");
        return;
    }
    ESP_ERROR_CHECK(nimble_port_init());
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_store_config_init();
    int relay_rc = ble_relay_init();
    if (relay_rc) ESP_LOGW(TAG, "Computer MIDI service unavailable (%d)", relay_rc);
    ESP_ERROR_CHECK(ble_npl_callout_init(&input_timer, nimble_port_get_dflt_eventq(), poll_input, NULL));
    nimble_port_freertos_init(host_task);
}
