/**
 * @file    node_cal.c
 * @brief   Kalibracja torow MCU — patrz node_cal.h, ADR 0004.
 *
 * Model y = c1 * y_nom + c0. Parametry CAL_*_C0 sa w jednostkach SI (V, A),
 * tory node_adc pracuja w jednostkach wielkosci (mV, uA, 0,1 V) — skala
 * w tablicy s_map. Wspolczynniki zapisywane przez CAL_POINT trafiaja do
 * konfiguracji w RAM; trwale po SAVE_CONFIG (jak kazdy WRITE_PARAM).
 */
#include "node_cal.h"
#include "node_adc.h"
#include "node_app.h"
#include "protocol_gen.h"
#include "wsc_config.h"
#include "wsc_i2c.h"
#include "wsc_mcp79410.h"
#include <string.h>

#define MIN_SPAN_REL 0.05f   /* punkty A i B roznia sie co najmniej o 5 % */

typedef struct {
    uint8_t        qty;
    node_adc_cal_t ch;
    uint8_t        p_c0;
    uint8_t        p_c1;
    float          c0_scale;   /* jednostka wielkosci na jednostke parametru C0 */
} cal_map_t;

static const cal_map_t s_map[NODE_ADC_CAL_N] = {
    { MPC_QTY_SUPPLY_VOLTAGE, NODE_ADC_CAL_VIN,   MPC_PARAM_CAL_VIN_C0,   MPC_PARAM_CAL_VIN_C1,   1000.0f    },
    { MPC_QTY_SUPPLY_CURRENT, NODE_ADC_CAL_ISENS, MPC_PARAM_CAL_ISENS_C0, MPC_PARAM_CAL_ISENS_C1, 1000000.0f },
    { MPC_QTY_TUBE_HV,        NODE_ADC_CAL_HV,    MPC_PARAM_CAL_HV_C0,    MPC_PARAM_CAL_HV_C1,    10.0f      },
};

typedef struct {
    bool  valid;
    float ref;
    float x;
} cal_pt_t;

static cal_pt_t s_pt_a[NODE_ADC_CAL_N];

static const cal_map_t *find_map(uint8_t qty)
{
    for (uint32_t i = 0; i < NODE_ADC_CAL_N; ++i) {
        if (s_map[i].qty == qty) { return &s_map[i]; }
    }
    return NULL;
}

static float cfg_f32(uint8_t id, float fallback)
{
    float v = fallback;
    (void)wsc_config_get_f32(id, &v);
    return v;
}

static bool in_range_f32(uint8_t id, float v)
{
    const mpc_param_desc_t *pd = wsc_config_desc(id);
    if (pd == NULL) { return false; }
    float lo, hi;
    memcpy(&lo, &pd->min, 4);
    memcpy(&hi, &pd->max, 4);
    return v >= lo && v <= hi;
}

static int32_t f32_bits(float v)
{
    int32_t b;
    memcpy(&b, &v, 4);
    return b;
}

static float absf(float x) { return (x < 0.0f) ? -x : x; }

void node_cal_apply_params(void)
{
    for (uint32_t i = 0; i < NODE_ADC_CAL_N; ++i) {
        const float c0 = cfg_f32(s_map[i].p_c0, 0.0f);
        const float c1 = cfg_f32(s_map[i].p_c1, 1.0f);
        node_adc_set_cal(s_map[i].ch, c0 * s_map[i].c0_scale, c1);
    }
}

/* Dni od 1970-01-01 dla daty gregorianskiej (H. Hinnant, days_from_civil). */
static int32_t days_from_civil(int32_t y, uint32_t m, uint32_t d)
{
    y -= (m <= 2u) ? 1 : 0;
    const int32_t era = (y >= 0 ? y : y - 399) / 400;
    const uint32_t yoe = (uint32_t)(y - era * 400);
    const uint32_t doy = (153u * (m + (m > 2u ? (uint32_t)-3 : 9u)) + 2u) / 5u + d - 1u;
    const uint32_t doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return era * 146097 + (int32_t)doe - 719468;
}

/* Czas UNIX z RTC; 0, gdy zegar nie byl ustawiany od startu albo brak RTC. */
static uint32_t rtc_unix(void)
{
    if (!node_app_time_synced() || !wsc_i2c_idle()) { return 0u; }
    uint8_t t[MPC_TIME_LEN];
    const bool ok = wsc_mcp79410_read_time(t);
    wsc_i2c_report(ok);
    if (!ok || t[MPC_TIME_OFF_MONTH] < 1u || t[MPC_TIME_OFF_MONTH] > 12u) { return 0u; }
    const int32_t days = days_from_civil(2000 + (int32_t)t[MPC_TIME_OFF_YEAR],
                                         t[MPC_TIME_OFF_MONTH], t[MPC_TIME_OFF_DAY]);
    return (uint32_t)days * 86400u + (uint32_t)t[MPC_TIME_OFF_HOUR] * 3600u
         + (uint32_t)t[MPC_TIME_OFF_MIN] * 60u + (uint32_t)t[MPC_TIME_OFF_SEC];
}

uint8_t node_cal_point(uint8_t qty, const uint8_t *data, uint8_t len, int32_t *x_out,
                       uint8_t changed[NODE_CAL_MAX_CHANGED], uint8_t *n_changed)
{
    *n_changed = 0u;
    const cal_map_t *m = find_map(qty);
    if (m == NULL || len < 5u || data[0] > 1u) { return MPC_ERR_BAD_PARAM; }

    int32_t lock = 1;
    (void)wsc_config_get(MPC_PARAM_CAL_LOCK, &lock);
    if (lock != 0) { return MPC_ERR_READONLY; }

    float x;
    if (!node_adc_nominal_avg(m->ch, &x, NULL)) { return MPC_ERR_NOT_READY; }
    int32_t ref_i;
    memcpy(&ref_i, &data[1], 4);
    const float ref = (float)ref_i;
    *x_out = (int32_t)((x >= 0.0f) ? (x + 0.5f) : (x - 0.5f));

    cal_pt_t *a = &s_pt_a[m->ch];
    if (data[0] == 0u) {                  /* punkt A: zapamietaj */
        a->valid = true;
        a->ref = ref;
        a->x = x;
        return MPC_OK;
    }

    /* Punkt B: wspolczynniki z pary punktow. */
    if (!a->valid) { return MPC_ERR_NOT_READY; }
    const float dx = x - a->x;
    const float span = (absf(x) > absf(a->x)) ? absf(x) : absf(a->x);
    if (absf(dx) < MIN_SPAN_REL * span || absf(dx) < 1.0f) { return MPC_ERR_OUT_OF_RANGE; }

    const float c1 = (ref - a->ref) / dx;
    const float c0 = (a->ref - c1 * a->x) / m->c0_scale;     /* w jednostkach parametru */
    if (!in_range_f32(m->p_c1, c1) || !in_range_f32(m->p_c0, c0)) {
        return MPC_ERR_OUT_OF_RANGE;                          /* nic nie zapisano */
    }

    (void)wsc_config_set(m->p_c1, f32_bits(c1));
    (void)wsc_config_set(m->p_c0, f32_bits(c0));
    (void)wsc_config_set(MPC_PARAM_CAL_DATE, (int32_t)rtc_unix());
    changed[0] = m->p_c1;
    changed[1] = m->p_c0;
    changed[2] = MPC_PARAM_CAL_DATE;
    *n_changed = 3u;
    a->valid = false;
    node_cal_apply_params();
    return MPC_OK;
}
