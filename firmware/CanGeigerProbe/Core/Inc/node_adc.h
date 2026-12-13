/**
 * @file    node_adc.h
 * @brief   Tory analogowe sondy: HV, napiecie i prad zasilania, VDDA, temperatura MCU.
 *
 * ADC1 w sekwencji 5 kanalow (CubeMX): IN10 HV_meas (PA5), IN11 VIN_SENSE
 * (PA6), IN12 I_SENS (PA7), VREFINT, czujnik temperatury. Nadprobkowanie 16x
 * z przesunieciem 2 daje wynik 14-bitowy (0..16380). Przeliczenia
 * ratiometryczne wzgledem VREFINT, stale kalibracyjne z pamieci systemowej.
 *
 * Skan na zadanie, DMA w trybie normalnym (ADR 0002), odbior w
 * node_adc_poll(). Wyniki w jednostkach rejestru wielkosci CanBusCommon:
 * TUBE_HV 0,1 V, SUPPLY_VOLTAGE mV, SUPPLY_CURRENT uA, VDDA mV,
 * MCU_TEMP 0,01 degC. Wspolczynniki nominalne — kalibracja CAL_* od E2.
 *
 * Zrodlo: CanGnssNode 22dbe14 (node_adc), rozszerzone o tor HV.
 */
#ifndef NODE_ADC_H
#define NODE_ADC_H

#include "main.h"
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool     valid;           /**< co najmniej jeden komplet pomiarow         */
    uint32_t vdda_mv;         /**< VDDA z VREFINT                             */
    int32_t  hv_dv;           /**< napiecie anodowe, 0,1 V (dzielnik 1:1001)  */
    int32_t  vin_mv;          /**< napiecie za D7 z dzielnika 1M/100k         */
    int32_t  iin_ua;          /**< prad wejsciowy z INA186A4 (G 200, 0,5 Ohm) */
    bool     iin_saturated;   /**< wyjscie INA186 przy gornej granicy ADC     */
    int32_t  temp_cdeg;       /**< temperatura MCU, 0,01 degC                 */
    uint16_t raw[5];          /**< surowe 14-bit: HV, VIN, I, VREF, TEMP      */
} node_adc_t;

/** Kalibracja ADC, zalaczenie INA186 (EN_I_SENS). */
void node_adc_init(ADC_HandleTypeDef *hadc);

/** Zleca konwersje sekwencji, gdy poprzednia sie zakonczyla. */
void node_adc_start(void);

/** Odbiera zakonczona konwersje i przelicza wyniki. true = nowy komplet. */
bool node_adc_poll(void);

/** Ostatnie wyniki. */
const node_adc_t *node_adc_get(void);

#ifdef __cplusplus
}
#endif

#endif /* NODE_ADC_H */
