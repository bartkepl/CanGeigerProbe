/**
 * @file    node_adc.c
 * @brief   Tory analogowe sondy — patrz node_adc.h.
 */
#include "node_adc.h"
#include <string.h>

/* Wynik 12-bitowy x 16 probek >> 2 = skala 14-bitowa. */
#define ADC_FS14          16380.0f      /* 4095 * 4 */
#define ADC_SAT14         16050u        /* ~98 % zakresu: wyjscie INA186 przy szynie */

/* Dzielnik HV: R9 + R10 (2 x 500 MOhm) / R11 1 MOhm -> HV = V_adc * 1001.
 * W jednostkach 0,1 V: HV[0,1 V] = V_adc[mV] * 1001 / 100. */
#define HV_DV_PER_MV      10.01f

/* Dzielnik VIN_SENSE: R25 1 MOhm / R26 100 kOhm -> V_zas = V_adc * 11 */
#define VIN_MV_PER_MV     11.0f

/* INA186A4: G = 200 V/V, bocznik 0,5 Ohm -> 100 mV/mA -> I[uA] = U[mV] * 10 */
#define ISENS_UA_PER_MV   10.0f

#define N_CH              5u
#define IQM_LO            (NODE_ADC_WIN / 4u)          /* odrzucone dolne 25 %  */
#define IQM_HI            (NODE_ADC_WIN - IQM_LO)      /* odrzucone gorne 25 %  */
#define NOM_HIST          8u                           /* pomiary w sredniej CAL_POINT */

static ADC_HandleTypeDef *s_hadc;
static volatile bool      s_done;
static bool               s_busy;
static uint8_t            s_scan;
static uint8_t            s_skips;       /* zlecenia pominiete przy trwajacej serii */
static uint16_t           s_dma[N_CH];
static uint16_t           s_win[NODE_ADC_WIN][N_CH];
static node_adc_t         s_out;

static float   s_c0[NODE_ADC_CAL_N];
static float   s_c1[NODE_ADC_CAL_N];
static float   s_nom[NODE_ADC_CAL_N][NOM_HIST];
static uint8_t s_nom_sat[NOM_HIST];   /* bit toru = nasycony w tym pomiarze */
static uint8_t s_nom_head;
static uint8_t s_nom_n;

void node_adc_init(ADC_HandleTypeDef *hadc)
{
    s_hadc = hadc;
    memset(&s_out, 0, sizeof(s_out));
    s_busy = false;
    s_done = false;
    s_nom_head = 0u;
    s_nom_n = 0u;
    for (uint32_t i = 0; i < NODE_ADC_CAL_N; ++i) {
        s_c0[i] = 0.0f;
        s_c1[i] = 1.0f;
    }

    /* INA186 zasilany z wyjscia PB0; zalaczony na stale. Impulsowe
     * zalaczanie (ADR 0002) po pomiarze czasu ustalania (krok E1 7). */
    HAL_GPIO_WritePin(EN_I_SENS_GPIO_Port, EN_I_SENS_Pin, GPIO_PIN_SET);

    (void)HAL_ADCEx_Calibration_Start(hadc, ADC_SINGLE_ENDED);
}

void node_adc_set_cal(node_adc_cal_t ch, float c0, float c1)
{
    if ((uint32_t)ch < NODE_ADC_CAL_N) {
        s_c0[ch] = c0;
        s_c1[ch] = c1;
    }
}

static void start_scan(void)
{
    s_done = false;
    if (HAL_ADC_Start_DMA(s_hadc, (uint32_t *)s_dma, N_CH) != HAL_OK) {
        s_busy = false;           /* seria przerwana; nastepna przy kolejnym okresie */
    }
}

void node_adc_start(void)
{
    if (s_hadc == NULL) {
        return;
    }
    if (s_busy) {
        /* Seria trwa ok. 135 ms; trzy kolejne pominiete okresy oznaczaja
         * zawieszony transfer — zatrzymanie i nowa seria. */
        if (++s_skips < 3u) {
            return;
        }
        (void)HAL_ADC_Stop_DMA(s_hadc);
    }
    s_skips = 0u;
    s_busy = true;
    s_scan = 0u;
    start_scan();
}

bool node_adc_busy(void)
{
    return s_busy;
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
    if (hadc == s_hadc) {
        s_done = true;
    }
}

/* IQM kanalu: sortowanie przez wstawianie, srednia srodkowej polowy. */
static float iqm(uint32_t ch)
{
    uint16_t v[NODE_ADC_WIN];
    for (uint32_t i = 0; i < NODE_ADC_WIN; ++i) {
        const uint16_t x = s_win[i][ch];
        uint32_t j = i;
        while (j > 0u && v[j - 1u] > x) { v[j] = v[j - 1u]; j--; }
        v[j] = x;
    }
    uint32_t sum = 0u;
    for (uint32_t i = IQM_LO; i < IQM_HI; ++i) { sum += v[i]; }
    return (float)sum / (float)(IQM_HI - IQM_LO);
}

static int32_t round_i32(float x)
{
    return (int32_t)((x >= 0.0f) ? (x + 0.5f) : (x - 0.5f));
}

static int32_t apply_cal(node_adc_cal_t ch, float nom)
{
    return round_i32(s_c1[ch] * nom + s_c0[ch]);
}

static void compute(void)
{
    const float r_hv   = iqm(0);
    const float r_vin  = iqm(1);
    const float r_i    = iqm(2);
    const float r_vref = iqm(3);
    const float r_temp = iqm(4);
    if (r_vref < 1.0f) {
        return;
    }

    /* VDDA = VREFINT_CAL_VREF * VREFINT_CAL / VREFINT(12 bit); VREFINT w skali 14 bit. */
    const float vdda = ((float)VREFINT_CAL_VREF * (float)(*VREFINT_CAL_ADDR) * 4.0f) / r_vref;
    const float mv_per_lsb = vdda / ADC_FS14;

    /* Temperatura: TS_CAL1/TS_CAL2 mierzone przy VDDA = TEMPSENSOR_CAL_VREFANALOG.
     * Odczyt sprowadzony do 12 bit i do napiecia odniesienia kalibracji. */
    const float ts_cal1 = (float)(*TEMPSENSOR_CAL1_ADDR);
    const float ts_cal2 = (float)(*TEMPSENSOR_CAL2_ADDR);
    const float raw12   = (r_temp / 4.0f) * (vdda / (float)TEMPSENSOR_CAL_VREFANALOG);
    const float t_c     = ((float)(TEMPSENSOR_CAL2_TEMP - TEMPSENSOR_CAL1_TEMP) * (raw12 - ts_cal1)
                           / (ts_cal2 - ts_cal1)) + (float)TEMPSENSOR_CAL1_TEMP;

    /* Wartosci nominalne (dzielniki i wzmocnienie wg schematu). */
    float nom[NODE_ADC_CAL_N];
    nom[NODE_ADC_CAL_VIN]   = r_vin * mv_per_lsb * VIN_MV_PER_MV;
    nom[NODE_ADC_CAL_ISENS] = r_i   * mv_per_lsb * ISENS_UA_PER_MV;
    nom[NODE_ADC_CAL_HV]    = r_hv  * mv_per_lsb * HV_DV_PER_MV;

    const float raw_of[NODE_ADC_CAL_N] = { r_vin, r_i, r_hv };
    uint8_t sat = 0u;
    for (uint32_t c = 0; c < NODE_ADC_CAL_N; ++c) {
        s_nom[c][s_nom_head] = nom[c];
        if (raw_of[c] >= (float)ADC_SAT14) { sat |= (uint8_t)(1u << c); }
    }
    s_nom_sat[s_nom_head] = sat;
    s_nom_head = (uint8_t)((s_nom_head + 1u) % NOM_HIST);
    if (s_nom_n < NOM_HIST) { s_nom_n++; }

    s_out.raw[0] = (uint16_t)(r_hv + 0.5f);
    s_out.raw[1] = (uint16_t)(r_vin + 0.5f);
    s_out.raw[2] = (uint16_t)(r_i + 0.5f);
    s_out.raw[3] = (uint16_t)(r_vref + 0.5f);
    s_out.raw[4] = (uint16_t)(r_temp + 0.5f);
    s_out.vdda_mv       = (uint32_t)(vdda + 0.5f);
    s_out.hv_dv         = apply_cal(NODE_ADC_CAL_HV, nom[NODE_ADC_CAL_HV]);
    s_out.vin_mv        = apply_cal(NODE_ADC_CAL_VIN, nom[NODE_ADC_CAL_VIN]);
    s_out.iin_ua        = apply_cal(NODE_ADC_CAL_ISENS, nom[NODE_ADC_CAL_ISENS]);
    s_out.iin_saturated = (s_out.raw[2] >= ADC_SAT14);
    s_out.temp_cdeg     = round_i32(t_c * 100.0f);
    s_out.seq++;
    s_out.valid         = true;
}

bool node_adc_poll(void)
{
    if (!s_done) {
        return false;
    }
    s_done = false;
    (void)HAL_ADC_Stop_DMA(s_hadc);
    memcpy(s_win[s_scan], s_dma, sizeof(s_dma));
    s_scan++;
    if (s_scan < NODE_ADC_WIN) {
        start_scan();
        return false;
    }
    s_busy = false;
    const uint32_t seq = s_out.seq;
    compute();
    return s_out.seq != seq;
}

const node_adc_t *node_adc_get(void)
{
    return &s_out;
}

bool node_adc_nominal(node_adc_cal_t ch, float *avg, float *spread)
{
    if ((uint32_t)ch >= NODE_ADC_CAL_N || s_nom_n < NOM_HIST) {
        return false;                             /* okno niepelne */
    }
    float sum = 0.0f;
    float lo = s_nom[ch][0];
    float hi = lo;
    for (uint32_t i = 0; i < NOM_HIST; ++i) {
        if ((s_nom_sat[i] & (1u << ch)) != 0u) { return false; }   /* nasycone */
        const float v = s_nom[ch][i];
        sum += v;
        if (v < lo) { lo = v; }
        if (v > hi) { hi = v; }
    }
    *avg = sum / (float)NOM_HIST;
    if (spread != NULL) { *spread = hi - lo; }
    return true;
}
