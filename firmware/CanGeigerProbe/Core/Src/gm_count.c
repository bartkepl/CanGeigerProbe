/**
 * @file    gm_count.c
 * @brief   Tor zliczania impulsow tuby — patrz gm_count.h.
 *
 * Obraz E1: starsze slowo licznika liczone programowo z przyrostow 16-bitowego
 * CNT (modulo 65536) przy kazdym odczycie. Petla glowna odczytuje licznik co
 * najmniej co 1 ms (SysTick budzi WFI), a CNT zawija sie po 65536 zboczach —
 * zapas wystarcza do ok. 65 MHz czestosci zliczen. Wersja z przerwaniem ARRM
 * (ETAPY.md, E3) wymaga korekty: flaga ARRM ustawia sie przy CNT = ARR,
 * jedno zbocze przed zawinieciem.
 */
#include "gm_count.h"

#define LPTIM_ARR_MAX  0xFFFFu

static DAC_HandleTypeDef   *s_hdac;
static COMP_HandleTypeDef  *s_hcomp;
static LPTIM_HandleTypeDef *s_hlptim;
static uint16_t             s_last_cnt;
static uint32_t             s_total;

static uint16_t read_cnt(void)
{
    /* LPTIM liczy asynchronicznie wzgledem APB: dwa kolejne odczyty musza byc
     * zgodne (RM0394, rejestr LPTIM_CNT). */
    uint32_t a, b;
    do {
        a = s_hlptim->Instance->CNT;
        b = s_hlptim->Instance->CNT;
    } while (a != b);
    return (uint16_t)a;
}

void gm_count_set_threshold(uint16_t threshold_mv, uint32_t vdda_mv)
{
    if (s_hdac == NULL || vdda_mv == 0u) {
        return;
    }
    uint32_t code = ((uint32_t)threshold_mv * 4095u + vdda_mv / 2u) / vdda_mv;
    if (code > 4095u) {
        code = 4095u;
    }
    (void)HAL_DAC_SetValue(s_hdac, DAC_CHANNEL_1, DAC_ALIGN_12B_R, code);
}

void gm_count_init(DAC_HandleTypeDef *hdac, COMP_HandleTypeDef *hcomp,
                   LPTIM_HandleTypeDef *hlptim, uint16_t threshold_mv, uint32_t vdda_mv)
{
    s_hdac   = hdac;
    s_hcomp  = hcomp;
    s_hlptim = hlptim;
    s_total  = 0u;

    gm_count_set_threshold(threshold_mv, vdda_mv);
    (void)HAL_DAC_Start(hdac, DAC_CHANNEL_1);
    (void)HAL_COMP_Start(hcomp);
    (void)HAL_LPTIM_Counter_Start(hlptim, LPTIM_ARR_MAX);
    s_last_cnt = read_cnt();
}

uint32_t gm_count_total(void)
{
    if (s_hlptim == NULL) {
        return 0u;
    }
    const uint16_t cnt = read_cnt();
    s_total += (uint16_t)(cnt - s_last_cnt);   /* przyrost modulo 65536 */
    s_last_cnt = cnt;
    return s_total;
}

uint8_t gm_count_comp_level(void)
{
    if (s_hcomp == NULL) {
        return 0u;
    }
    return (HAL_COMP_GetOutputLevel(s_hcomp) == COMP_OUTPUT_LEVEL_HIGH) ? 1u : 0u;
}
