/**
 * @file    node_cal.c
 * @brief   Kalibracja torow MCU — porty wspolnego silnika wsc_cal (ADR 0010
 *          CanBusCommon) i przeniesienie CAL_* na tory node_adc. Metrologia:
 *          ADR 0004 sondy.
 *
 * Wspolczynniki C0 sa w jednostkach SI (V, A), tory node_adc pracuja
 * w jednostkach wielkosci (mV, uA, 0,1 V); przeliczenie robi wsc_cal_coeffs
 * wg skali z rejestru wielkosci (mpc_cal_channels[]).
 */
#include "node_cal.h"
#include "node_adc.h"
#include "node_app.h"
#include "protocol_gen.h"
#include "wsc_cal.h"
#include "wsc_i2c.h"
#include "wsc_mcp79410.h"

static const struct { uint8_t qty; node_adc_cal_t ch; } s_map[NODE_ADC_CAL_N] = {
    { MPC_QTY_SUPPLY_VOLTAGE, NODE_ADC_CAL_VIN   },
    { MPC_QTY_SUPPLY_CURRENT, NODE_ADC_CAL_ISENS },
    { MPC_QTY_TUBE_HV,        NODE_ADC_CAL_HV    },
};

static int find_ch(uint8_t qty)
{
    for (uint32_t i = 0; i < NODE_ADC_CAL_N; ++i) {
        if (s_map[i].qty == qty) { return (int)s_map[i].ch; }
    }
    return -1;
}

static bool port_nominal(uint8_t qty, float *avg, uint16_t *spread)
{
    const int ch = find_ch(qty);
    float sp = 0.0f;
    if (ch < 0 || !node_adc_nominal((node_adc_cal_t)ch, avg, &sp)) { return false; }
    if (spread != NULL) {
        *spread = (sp >= 65535.0f) ? 65535u : (uint16_t)(sp + 0.5f);
    }
    return true;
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

static void port_changed(uint8_t qty)
{
    (void)qty;
    node_cal_apply_params();
}

static const wsc_cal_port_t s_port = {
    .nominal     = port_nominal,
    .rtc_unix    = rtc_unix,
    .changed     = port_changed,
    .with_spread = true,
};

void node_cal_init(void)
{
    wsc_cal_init(&s_port);
}

void node_cal_apply_params(void)
{
    for (uint32_t i = 0; i < NODE_ADC_CAL_N; ++i) {
        float c0 = 0.0f, c1 = 1.0f;
        (void)wsc_cal_coeffs(s_map[i].qty, &c0, &c1);
        node_adc_set_cal(s_map[i].ch, c0, c1);
    }
}
