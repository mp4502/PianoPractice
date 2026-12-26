#include "ble_relay.h"
#include "relay_transport.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#if !CONFIG_BT_NIMBLE_ROLE_PERIPHERAL || !CONFIG_BT_NIMBLE_ROLE_BROADCASTER || \
    !CONFIG_BT_NIMBLE_GATT_SERVER || CONFIG_BT_NIMBLE_MAX_CONNECTIONS < 2
#error "BLE MIDI relay requires updated sdkconfig.defaults. Build with a new SDKCONFIG as described in README.md."
#endif

static const char *TAG = "pc_midi";
static uint16_t pc_value;

// NimBLE expects the 128-bit UUID bytes least-significant first.
// 03B80E5A-EDE8-4B33-A751-6CE34EC4C700
const ble_uuid128_t midi_service = BLE_UUID128_INIT(
    0x00, 0xc7, 0xc4, 0x4e, 0xe3, 0x6c, 0x51, 0xa7,
    0x33, 0x4b, 0xe8, 0xed, 0x5a, 0x0e, 0xb8, 0x03);
// 7772E5DB-3868-4112-A1A9-F2669D106BF3
const ble_uuid128_t midi_io = BLE_UUID128_INIT(
    0xf3, 0x6b, 0x10, 0x9d, 0x66, 0xf2, 0xa9, 0xa1,
    0x12, 0x41, 0x68, 0x38, 0xdb, 0xe5, 0x72, 0x77);

static int midi_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    // BlueZ probes the value before subscribing. Return an empty value and
    // discard writes: computer playback must never feed the piano or scorer.
    return ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR || ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR
        ? 0 : BLE_ATT_ERR_UNLIKELY;
}

static const struct ble_gatt_svc_def services[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &midi_service.u,
        .characteristics = (const struct ble_gatt_chr_def[]) {
            {
                .uuid = &midi_io.u,
                .val_handle = &pc_value,
                .access_cb = midi_access,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC |
                         BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_ENC |
                         BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_NOTIFY_INDICATE_ENC,
            },
            {0}
        }
    },
    {0}
};

int ble_relay_init(void)
{
    ble_svc_gap_init();
    ble_svc_gatt_init();
    int rc = ble_svc_gap_device_name_set(RELAY_NAME);
    if (!rc) rc = ble_gatts_count_cfg(services);
    if (!rc) rc = ble_gatts_add_svcs(services);
    return rc;
}

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

void relay_disconnect(uint16_t conn)
{
    int rc = ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    if (rc == BLE_HS_ENOTCONN) relay_disconnected(conn);
    else if (rc && rc != BLE_HS_EALREADY) ESP_LOGW(TAG, "Disconnect failed (%d)", rc);
}

// NimBLE binds the advertising callback to the inbound link. In particular
// none of its connect/disconnect or security events change the piano peer.
static int pc_event(struct ble_gap_event *e, void *arg)
{
    struct ble_gap_conn_desc desc;
    switch (e->type) {
    case BLE_GAP_EVENT_ADV_COMPLETE:
        if (e->adv_complete.reason)
            relay_advertising_ended(e->adv_complete.reason == BLE_HS_ETIMEOUT);
        break;
    case BLE_GAP_EVENT_CONNECT: {
        uint16_t conn = e->connect.conn_handle;
        if (e->connect.status) {
            relay_advertising_ended(false);
        } else if (!relay_connected(conn, now_ms())) {
            relay_disconnect(conn); // cancelled while the controller was connecting
        } else if (!ble_gap_conn_find(conn, &desc) && desc.sec_state.encrypted) {
            relay_security(conn, true, now_ms());
        } else {
            int rc = ble_gap_security_initiate(conn);
            if (rc && rc != BLE_HS_EALREADY) relay_security(conn, false, now_ms());
        }
        break;
    }
    case BLE_GAP_EVENT_ENC_CHANGE: {
        uint16_t conn = e->enc_change.conn_handle;
        relay_security(conn, !e->enc_change.status && !ble_gap_conn_find(conn, &desc) &&
                             desc.sec_state.encrypted, now_ms());
        break;
    }
    case BLE_GAP_EVENT_SUBSCRIBE:
        if (e->subscribe.attr_handle == pc_value) {
            relay_subscribed(e->subscribe.conn_handle, e->subscribe.cur_notify, now_ms());
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        relay_disconnected(e->disconnect.conn.conn_handle);
        break;
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        // Only replace a stale bond for this inbound peer during pairing.
        // Never evict the oldest bond (which could belong to the piano).
        uint16_t conn = e->repeat_pairing.conn_handle;
        if (relay_pairing(conn) && !ble_gap_conn_find(conn, &desc) &&
            !desc.sec_state.encrypted && !ble_store_util_delete_peer(&desc.peer_id_addr)) {
            return BLE_GAP_REPEAT_PAIRING_RETRY;
        }
        return BLE_GAP_REPEAT_PAIRING_IGNORE;
    }
    default:
        break;
    }
    return 0;
}

bool relay_advertise(uint8_t addr_type)
{
    if (!pc_value) return false;
    _Static_assert(sizeof(RELAY_NAME) - 1 <= 8, "BLE flags + MIDI UUID + name must fit in 31 bytes");
    const struct ble_hs_adv_fields fields = {
        .flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP,
        .uuids128 = &midi_service, .num_uuids128 = 1, .uuids128_is_complete = 1,
        .name = (const uint8_t *)RELAY_NAME, .name_len = sizeof(RELAY_NAME)-1,
        .name_is_complete = 1,
    };
    const struct ble_gap_adv_params params = {
        .conn_mode = BLE_GAP_CONN_MODE_UND, .disc_mode = BLE_GAP_DISC_MODE_GEN,
    };
    int rc = ble_gap_adv_set_fields(&fields);
    if (!rc) rc = ble_gap_adv_start(addr_type, NULL, RELAY_WINDOW_SECONDS * 1000,
                                     &params, pc_event, NULL);
    if (rc) ESP_LOGW(TAG, "Advertising failed (%d)", rc);
    return rc == 0;
}

void relay_cancel_advertising(void)
{
    int rc = ble_gap_adv_stop();
    if (rc && rc != BLE_HS_EALREADY) ESP_LOGW(TAG, "Stop advertising failed (%d)", rc);
}

size_t relay_payload_size(uint16_t conn)
{
    uint16_t mtu = ble_att_mtu(conn);
    return mtu >= 23 ? mtu - 3 : 0;
}

bool relay_notify(uint16_t conn, const uint8_t *data, size_t len)
{
    // Keep mbufs available for piano RX and signaling under backpressure.
    if (os_msys_num_free() < 6) return false;
    struct os_mbuf *om = ble_hs_mbuf_from_flat(data, len);
    if (!om) return false;
    // Ownership passes to NimBLE even on error.
    return ble_gatts_notify_custom(conn, pc_value, om) == 0;
}
