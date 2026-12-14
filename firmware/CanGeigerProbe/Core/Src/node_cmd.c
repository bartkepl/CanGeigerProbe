/**
 * @file    node_cmd.c
 * @brief   Dyspozytor komend REQUEST — patrz node_cmd.h.
 */
#include "node_cmd.h"
#include "node_app.h"
#include "node_tx.h"
#include "node_adc.h"
#include "node_cal.h"
#include "wsc_cal.h"
#include "gm_count.h"
#include "protocol_gen.h"
#include "wsc_config.h"
#include "wsc_i2c.h"
#include "wsc_mcp79410.h"
#include "wsc_status.h"
#include <string.h>

/* GET_HV_STATUS: STATE (device.yaml) */
#define HV_STATE_OFF 0u

static void send_config_changed(uint8_t param_id);

static int32_t cfg(uint8_t id, int32_t fallback)
{
    int32_t v = fallback;
    (void)wsc_config_get(id, &v);
    return v;
}

/* LIST_SENSORS: rekordy 2 B [id czujnika, status MPC_SSTAT_*], wg mpc_sensor_ids. */
static void cmd_list_sensors(uint8_t arg)
{
    uint8_t buf[MPC_REC_SENSOR_ENTRY_LEN * MPC_REC_SENSOR_ENTRY_PER_SEG];
    uint8_t n = 0u, idx = 0u;
    for (uint8_t i = 0; i < MPC_SENSOR_COUNT; ++i) {
        buf[n + MPC_REC_SENSOR_ENTRY_OFF_SENSOR] = mpc_sensor_ids[i];
        buf[n + MPC_REC_SENSOR_ENTRY_OFF_STATUS] = node_app_sensor_status(i);
        n = (uint8_t)(n + MPC_REC_SENSOR_ENTRY_LEN);
        const bool last = (i + 1u == MPC_SENSOR_COUNT);
        if (n == sizeof(buf) || last) {
            node_tx_stream_seg(MPC_REQ_LIST_SENSORS, arg, idx++, last, buf, n);
            n = 0u;
        }
    }
}

/* READ_SENSOR: rekordy sensor_reading 6 B [QTY, VALUE i32, READING_STATUS].
 * Wartosci po kalibracji (ADR 0004). RANGE_LIMITS nie jest zglaszane; jedyny
 * status inny niz OK to ERR_HIGH przy nasyceniu wyjscia INA186 (granica
 * zakresu przetwornika). */
static void cmd_read_sensor(uint8_t arg)
{
    const uint8_t op = MPC_REQ_READ_SENSOR;
    uint8_t idx = 0xFFu;
    for (uint8_t i = 0; i < MPC_SENSOR_COUNT; ++i) {
        if (mpc_sensor_ids[i] == arg) { idx = i; break; }
    }
    if (idx == 0xFFu) { node_tx_response(op, arg, MPC_ERR_BAD_PARAM, NULL, 0u); return; }
    const uint8_t st = node_app_sensor_status(idx);
    if (st == MPC_SSTAT_FAULT) { node_tx_response(op, arg, MPC_ERR_SENSOR_FAULT, NULL, 0u); return; }
    if (st != MPC_SSTAT_PRESENT) { node_tx_response(op, arg, MPC_ERR_SENSOR_ABSENT, NULL, 0u); return; }
    const node_adc_t *a = node_adc_get();
    if (!a->valid) { node_tx_response(op, arg, MPC_ERR_NOT_READY, NULL, 0u); return; }

    uint8_t qty[2];
    int32_t val[2];
    uint8_t rst[2] = { MPC_RSTAT_OK, MPC_RSTAT_OK };
    uint8_t n = 0u;
    switch (arg) {
        case MPC_SENSOR_HV_MONITOR:
            qty[n] = MPC_QTY_TUBE_HV;        val[n++] = a->hv_dv;  break;
        case MPC_SENSOR_SUPPLY_MON:
            qty[n] = MPC_QTY_SUPPLY_VOLTAGE; val[n++] = a->vin_mv;
            qty[n] = MPC_QTY_SUPPLY_CURRENT; val[n]   = a->iin_ua;
            if (a->iin_saturated) { rst[n] = MPC_RSTAT_ERR_HIGH; }
            n++;
            break;
        case MPC_SENSOR_MCU:
            qty[n] = MPC_QTY_MCU_TEMP;       val[n++] = a->temp_cdeg;
            qty[n] = MPC_QTY_VDDA;           val[n++] = (int32_t)a->vdda_mv;
            break;
        default:
            node_tx_response(op, arg, MPC_ERR_SENSOR_ABSENT, NULL, 0u);
            return;
    }
    for (uint8_t i = 0; i < n; ++i) {
        uint8_t r[MPC_REC_SENSOR_READING_LEN];
        r[MPC_REC_SENSOR_READING_OFF_QTY] = qty[i];
        put_u32(&r[MPC_REC_SENSOR_READING_OFF_VALUE], (uint32_t)val[i]);
        r[MPC_REC_SENSOR_READING_OFF_READING_STATUS] = rst[i];
        node_tx_stream_seg(op, arg, i, (uint8_t)(i + 1u) == n, r, sizeof(r));
    }
}

/* CAL_POINT 0x23 (rewizja 2.2, ADR 0010): silnik wsc_cal, porty w node_cal. */
static void cmd_cal_point(const wsc_frame_t *f, uint8_t arg)
{
    uint8_t d[MPC_CAL_POINT_RESP_LEN];
    uint8_t dlen = 0u;
    uint8_t changed[WSC_CAL_MAX_CHANGED];
    uint8_t nch = 0u;
    const uint8_t st = wsc_cal_point(arg, f->data, f->dlc, HAL_GetTick(),
                                     d, &dlen, changed, &nch);
    if (st != MPC_OK) { node_tx_response(MPC_REQ_CAL_POINT, arg, st, NULL, 0u); return; }
    node_tx_response(MPC_REQ_CAL_POINT, arg, MPC_OK, d, dlen);
    for (uint8_t i = 0; i < nch; ++i) { send_config_changed(changed[i]); }
}

/* --------------------------------------------------------------------------- */
static void cmd_get_info(uint8_t arg)
{
    uint8_t b[MPC_INFO_LEN];
    memset(b, 0, sizeof(b));                    /* jawne zerowanie (CONFORMANCE) */
    b[MPC_INFO_OFF_PROTO_VERSION] = MPC_PROTO_VERSION;
    b[MPC_INFO_OFF_FW_MAJOR]      = MPC_FW_VERSION_MAJOR;
    b[MPC_INFO_OFF_FW_MINOR]      = MPC_FW_VERSION_MINOR;
    b[MPC_INFO_OFF_NODE]          = node_tx_node();
    b[MPC_INFO_OFF_HW_MAJOR]      = MPC_HW_VERSION_MAJOR;
    b[MPC_INFO_OFF_HW_MINOR]      = MPC_HW_VERSION_MINOR;
    put_u16(&b[MPC_INFO_OFF_BUILD_REVISION], MPC_BUILD_REVISION);
#ifdef DEBUG
    b[MPC_INFO_OFF_BUILD_FLAGS]   = MPC_INFO_FLAG_DEBUG;
#endif
    memcpy(&b[MPC_INFO_OFF_UID], (const void *)UID_BASE, 12u);
    put_u16(&b[MPC_INFO_OFF_DEVICE_TYPE], MPC_DEVICE_TYPE);
    b[MPC_INFO_OFF_PROFILE_VERSION] = MPC_PROFILE_VERSION;
    put_u32(&b[MPC_INFO_OFF_CAPABILITIES], NODE_CAPABILITIES);
    node_tx_stream_blob(MPC_REQ_GET_INFO, arg, b, sizeof(b));
}

static void cmd_get_counters(uint8_t arg)
{
    uint8_t b[MPC_COUNTERS_LEN];
    memset(b, 0, sizeof(b));
    put_u32(&b[MPC_COUNTERS_OFF_RX_FRAMES],  wsc_can_rx_count());
    put_u32(&b[MPC_COUNTERS_OFF_TX_FRAMES],  wsc_can_tx_count());
    put_u16(&b[MPC_COUNTERS_OFF_TX_DROPPED], sat16(wsc_can_tx_dropped()));
    put_u16(&b[MPC_COUNTERS_OFF_RX_DROPPED], sat16(wsc_can_rx_dropped()));
    put_u16(&b[MPC_COUNTERS_OFF_BUSOFF],     sat16(wsc_can_busoff_count()));
    put_u16(&b[MPC_COUNTERS_OFF_I2C_ERR],    sat16(wsc_i2c_errors()));
    node_tx_stream_blob(MPC_REQ_GET_COUNTERS, arg, b, sizeof(b));
}

/* READ_RAW_COUNTS: 8 B wg device.yaml — COUNTS u32, ELAPSED_MS u32. */
static void cmd_read_raw_counts(uint8_t arg)
{
    uint8_t b[8];
    put_u32(&b[0], gm_count_total());
    put_u32(&b[4], HAL_GetTick());
    node_tx_stream_blob(MPC_REQ_READ_RAW_COUNTS, arg, b, sizeof(b));
}

/* GET_HV_STATUS: 8 B wg device.yaml. Generator wylaczony (do E4), HV_MEAS
 * z toru PA5. */
static void cmd_get_hv_status(uint8_t arg)
{
    const node_adc_t *a = node_adc_get();
    uint8_t b[8];
    memset(b, 0, sizeof(b));
    b[0] = HV_STATE_OFF;
    b[1] = 0u;                                          /* LAST_FAULT: brak */
    put_u16(&b[2], a->valid ? sat16((uint32_t)(a->hv_dv < 0 ? 0 : a->hv_dv)) : 0u);
    put_u16(&b[4], 0u);                                 /* PULSES_PER_S */
    put_u16(&b[6], 0u);                                 /* DUTY */
    node_tx_stream_blob(MPC_REQ_GET_HV_STATUS, arg, b, sizeof(b));
}

static void send_config_changed(uint8_t param_id)
{
    uint8_t d[MPC_EVT_CONFIG_CHANGED_LEN];
    d[MPC_EVT_CONFIG_CHANGED_OFF_PARAM_ID] = param_id;
    d[MPC_EVT_CONFIG_CHANGED_OFF_SOURCE]   = MPC_EVT_CONFIG_CHANGED_SOURCE_CAN;
    node_tx_event(MPC_EVTSRC_SYSTEM, MPC_EVT_CONFIG_CHANGED, d, sizeof(d));
}

static void cmd_read_param(uint8_t arg)
{
    int32_t v;
    const int st = wsc_config_get(arg, &v);
    if (st != MPC_OK) {
        node_tx_response(MPC_REQ_READ_PARAM, arg, (uint8_t)st, NULL, 0u);
        return;
    }
    uint8_t b[4];
    put_u32(b, (uint32_t)v);
    node_tx_response(MPC_REQ_READ_PARAM, arg, MPC_OK, b,
                     wsc_param_type_size(wsc_config_desc(arg)->type));
}

static void cmd_write_param(const wsc_frame_t *f, uint8_t arg)
{
    const uint8_t op = MPC_REQ_WRITE_PARAM;
    const mpc_param_desc_t *pd = wsc_config_desc(arg);
    if (pd == NULL) { node_tx_response(op, arg, MPC_ERR_BAD_PARAM, NULL, 0u); return; }
    /* Blokada kalibracji: parametry CALIBRATION tylko przy CAL_LOCK = 0. */
    if ((pd->flags & MPC_PFLAG_CALIBRATION) != 0u && cfg(MPC_PARAM_CAL_LOCK, 1) != 0) {
        node_tx_response(op, arg, MPC_ERR_READONLY, NULL, 0u);
        return;
    }
    const uint8_t sz = wsc_param_type_size(pd->type);
    if (f->dlc < sz) { node_tx_response(op, arg, MPC_ERR_BAD_PARAM, NULL, 0u); return; }
    int32_t v = 0;
    memcpy(&v, f->data, sz);
    if (pd->type == MPC_PTYPE_I16) { v = (int16_t)v; }   /* rozszerzenie znaku */
    const int st = wsc_config_set(arg, v);
    node_tx_response(op, arg, (uint8_t)st, NULL, 0u);    /* odpowiedz spod starego adresu */
    if (st == MPC_OK) {
        node_app_apply_params();
        send_config_changed(arg);
    }
}

/* LIST_PARAMS: rekordy 3 B [id, typ, flagi: bit0 RW, bit1 NV, bit2 CALIBRATION]. */
static void cmd_list_params(uint8_t arg)
{
    uint8_t buf[6];
    uint8_t n = 0u, idx = 0u;
    for (uint32_t i = 0; i < MPC_PARAM_COUNT; ++i) {
        const mpc_param_desc_t *pd = &mpc_param_table[i];
        uint8_t fl = 0u;
        if (pd->access  == MPC_ACC_RW)             { fl |= 0x01u; }
        if (pd->storage == MPC_STORE_NV)           { fl |= 0x02u; }
        if (pd->flags & MPC_PFLAG_CALIBRATION)     { fl |= 0x04u; }
        buf[n++] = pd->id;
        buf[n++] = pd->type;
        buf[n++] = fl;
        const bool last = (i + 1u == MPC_PARAM_COUNT);
        if (n == sizeof(buf) || last) {
            node_tx_stream_seg(MPC_REQ_LIST_PARAMS, arg, idx++, last, buf, n);
            n = 0u;
        }
    }
}

/* LIST_CHANNELS: rekordy 2 B [quantity_id, flagi: bit0 aktywny = VALID]. */
static void cmd_list_channels(uint8_t arg)
{
    uint8_t buf[6];
    uint8_t n = 0u, idx = 0u;
    for (uint32_t i = 0; i < MPC_CHANNEL_COUNT; ++i) {
        const uint8_t ch = mpc_channel_ids[i];
        int32_t v;
        uint8_t fl = 0u;
        const bool live = node_app_channel_value(ch, &v, &fl) && (fl & MPC_TLM_FLAG_VALID);
        buf[n++] = ch;
        buf[n++] = live ? 0x01u : 0x00u;
        const bool last = (i + 1u == MPC_CHANNEL_COUNT);
        if (n == sizeof(buf) || last) {
            node_tx_stream_seg(MPC_REQ_LIST_CHANNELS, arg, idx++, last, buf, n);
            n = 0u;
        }
    }
}

static void cmd_read_avg(uint8_t arg)
{
    bool listed = false;
    for (uint32_t i = 0; i < MPC_CHANNEL_COUNT; ++i) {
        if (mpc_channel_ids[i] == arg) { listed = true; break; }
    }
    if (!listed) { node_tx_response(MPC_REQ_READ_AVG, arg, MPC_ERR_BAD_PARAM, NULL, 0u); return; }
    int32_t v = 0;
    uint8_t fl = 0u;
    if (!node_app_channel_value(arg, &v, &fl)) { v = 0; fl = 0u; }
    uint8_t d[MPC_READ_AVG_LEN];
    d[MPC_READ_AVG_OFF_FLAGS] = fl;
    put_u32(&d[MPC_READ_AVG_OFF_VALUE], (uint32_t)v);
    node_tx_response(MPC_REQ_READ_AVG, arg, MPC_OK, d, MPC_READ_AVG_LEN);
}

/* Czas z MCP79410: transakcje blokujace, wykonywane gdy kolejka I2C pusta. */
static void cmd_get_time(uint8_t arg)
{
    const uint8_t op = MPC_REQ_GET_TIME;
    if (!wsc_i2c_idle()) { node_tx_response(op, arg, MPC_ERR_BUSY, NULL, 0u); return; }
    uint8_t t[MPC_TIME_LEN];
    const bool ok = wsc_mcp79410_read_time(t);
    wsc_i2c_report(ok);
    if (ok) { node_tx_response(op, arg, MPC_OK, t, MPC_TIME_LEN); }
    else    { node_tx_response(op, arg, MPC_ERR_SENSOR_ABSENT, NULL, 0u); }
}

static void cmd_set_time(const wsc_frame_t *f, uint8_t arg)
{
    const uint8_t op = MPC_REQ_SET_TIME;
    if (f->dlc < MPC_TIME_LEN) { node_tx_response(op, arg, MPC_ERR_BAD_PARAM, NULL, 0u); return; }
    if (!wsc_i2c_idle()) { node_tx_response(op, arg, MPC_ERR_BUSY, NULL, 0u); return; }
    const bool ok = wsc_mcp79410_write_time(f->data);
    wsc_i2c_report(ok);
    if (ok) { node_app_note_time_set(); node_tx_response(op, arg, MPC_OK, NULL, 0u); }
    else    { node_tx_response(op, arg, MPC_ERR_SENSOR_ABSENT, NULL, 0u); }
}

static void cmd_get_status_ext(uint8_t arg)
{
    uint8_t d[MPC_STATUS_EXT_LEN];
    node_app_status_ext(d);
    node_tx_stream_blob(MPC_REQ_GET_STATUS_EXT, arg, d, sizeof(d));
}

/* SELF_TEST: ten sam zestaw co POST; odpowiedz niesie maske (0 = sprawny).
 * Test RAM niszczy SRAM2 — nieuzywana przez aplikacje. */
static void cmd_self_test(uint8_t arg)
{
    const uint8_t mask = node_app_post();
    node_tx_response(MPC_REQ_SELF_TEST, arg, MPC_OK, &mask, 1u);
}

/* --------------------------------------------------------------------------- */
void node_cmd_handle(const wsc_frame_t *f)
{
    const uint8_t node = (uint8_t)MPC_ID_NODE(f->id);
    const uint8_t op   = (uint8_t)MPC_ID_OBJ(f->id);
    const uint8_t arg  = (uint8_t)MPC_ID_ARG(f->id);
    if (node != node_tx_node() && node != MPC_NODE_BROADCAST) { return; }

    switch (op) {
        case MPC_REQ_PING:
            node_tx_response(op, arg, MPC_OK, NULL, 0u);
            break;

        case MPC_REQ_GET_INFO:
            cmd_get_info(arg);
            break;

        case MPC_REQ_GET_STATUS: {
            uint8_t st[MPC_STATUS_LEN];
            node_app_status(st);
            node_tx_response(op, arg, MPC_OK, st, MPC_STATUS_LEN);
            break;
        }

        case MPC_REQ_GET_CAPABILITIES: {
            uint8_t c[4];
            put_u32(c, NODE_CAPABILITIES);
            node_tx_response(op, arg, MPC_OK, c, 4u);
            break;
        }

        case MPC_REQ_READ_AVG: cmd_read_avg(arg);    break;
        case MPC_REQ_GET_TIME: cmd_get_time(arg);    break;
        case MPC_REQ_SET_TIME: cmd_set_time(f, arg); break;

        case MPC_REQ_RESET:
            if (f->dlc < 1u || f->data[0] != MPC_GUARD_RESET) {
                node_tx_response(op, arg, MPC_ERR_BAD_PARAM, NULL, 0u);
                break;
            }
            node_tx_response(op, arg, MPC_OK, NULL, 0u);
            node_app_request_reset(false);
            break;

        case MPC_REQ_ENTER_BOOTLOADER:
            if (f->dlc < 1u || f->data[0] != MPC_GUARD_ENTER_BOOTLOADER) {
                node_tx_response(op, arg, MPC_ERR_BAD_PARAM, NULL, 0u);
                break;
            }
            node_tx_response(op, arg, MPC_OK, NULL, 0u);
            node_app_request_reset(true);
            break;

        case MPC_REQ_GET_COUNTERS:
            cmd_get_counters(arg);
            break;

        case MPC_REQ_GET_STATUS_EXT: cmd_get_status_ext(arg); break;
        case MPC_REQ_LIST_SENSORS:   cmd_list_sensors(arg);   break;
        case MPC_REQ_READ_SENSOR:    cmd_read_sensor(arg);    break;
        case MPC_REQ_CAL_POINT:      cmd_cal_point(f, arg);   break;
        case MPC_REQ_SELF_TEST:      cmd_self_test(arg);      break;

        case MPC_REQ_CLEAR_COUNTERS:
            node_app_clear_counters();
            node_tx_response(op, arg, MPC_OK, NULL, 0u);
            break;

        case MPC_REQ_READ_PARAM:    cmd_read_param(arg); break;
        case MPC_REQ_WRITE_PARAM:   cmd_write_param(f, arg); break;
        case MPC_REQ_LIST_PARAMS:   cmd_list_params(arg); break;
        case MPC_REQ_LIST_CHANNELS: cmd_list_channels(arg); break;

        case MPC_REQ_SAVE_CONFIG: {
            const int rc = wsc_config_save();
            wsc_status_note_nvm_error(rc != 0);
            node_tx_response(op, arg, (rc == 0) ? MPC_OK : MPC_ERR_BUSY, NULL, 0u);
            break;
        }

        case MPC_REQ_LOAD_DEFAULTS:
            /* Kasuje konfiguracje z kalibracja: bajt zabezpieczajacy jak RESET.
             * Zmiana w RAM; trwala dopiero po SAVE_CONFIG. */
            if (f->dlc < 1u || f->data[0] != MPC_GUARD_LOAD_DEFAULTS) {
                node_tx_response(op, arg, MPC_ERR_BAD_PARAM, NULL, 0u);
                break;
            }
            wsc_config_load_defaults();
            wsc_cal_reset();               /* porzucenie punktow A */
            node_tx_response(op, arg, MPC_OK, NULL, 0u);
            node_app_apply_params();
            break;

        case MPC_REQ_SET_TIME_SYNC:
            /* Rozgloszenie bez odpowiedzi (CONFORMANCE); odbiornik osi
             * czasu poziomu 1 (TIME_SYNC, ADR 0007 CanBusCommon). */
            node_app_time_sync_rx(arg, f->data, f->dlc);
            break;

        case MPC_REQ_READ_RAW_COUNTS: cmd_read_raw_counts(arg); break;
        case MPC_REQ_GET_HV_STATUS:   cmd_get_hv_status(arg); break;

        default:
            node_tx_response(op, arg, MPC_ERR_UNKNOWN_CMD, NULL, 0u);
            break;
    }
}
