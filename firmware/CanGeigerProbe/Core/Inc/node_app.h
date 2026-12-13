/**
 * @file    node_app.h
 * @brief   Aplikacja CanGeigerProbe — obraz etapu E1 (uruchomienie sprzetu).
 *
 * Wszystkie ramki na magistrali sa ramkami CanBusCommon (profil 2, rewizja
 * 2.1): identyfikatory, kody i uklady ladunkow pochodza z protocol_gen.h,
 * generowanego z common.yaml i protocol/device.yaml. Diagnostyka wylacznie
 * przez magistrale (docs/E1_URUCHOMIENIE.md).
 *
 * Zakres obrazu E1 (pelna zgodnosc z testerem canconf jest kryterium E2):
 *   - zdarzenia BOOT, HEARTBEAT, SENSOR_FAULT / SENSOR_BACK, BUS_RECOVERED;
 *   - telemetria: SUPPLY_VOLTAGE, SUPPLY_CURRENT, MCU_TEMP, VDDA; kanaly
 *     radiometryczne i TUBE_HV z VALID = 0 do E3/E4 (device.yaml);
 *   - komendy: PING, GET_INFO, GET_STATUS, GET_CAPABILITIES, READ_AVG,
 *     GET_TIME, SET_TIME, RESET, ENTER_BOOTLOADER, GET_COUNTERS,
 *     CLEAR_COUNTERS oraz wlasne READ_RAW_COUNTS (tor zliczania) i
 *     GET_HV_STATUS (generator wylaczony, odczyt toru HV); pozostale
 *     -> ERR_UNKNOWN_CMD; SET_TIME_SYNC przyjmowane bez odpowiedzi;
 *   - E2 (od build 3): parametry z NVM (wsc_config + strona 0x0803F800),
 *     READ_PARAM, WRITE_PARAM (blokada CAL_LOCK, zdarzenie CONFIG_CHANGED,
 *     zmiana dziala od razu), SAVE_CONFIG, LOAD_DEFAULTS, LIST_PARAMS,
 *     LIST_CHANNELS;
 *   - CAPABILITIES zglasza wylacznie zaimplementowane zdolnosci
 *     (NODE_CAPABILITIES = 0x0000_05DD).
 *
 * Generator HV pozostaje wylaczony: TIM2 nie jest uruchamiany, PA2 (bramka
 * klucza) trzymana nisko przez R7 (ADR 0003 p. 5).
 *
 */
#ifndef NODE_APP_H
#define NODE_APP_H

#include "main.h"

#ifdef __cplusplus
extern "C" {
#endif

void node_app_init(void);
void node_app_poll(void);

#ifdef __cplusplus
}
#endif

#endif /* NODE_APP_H */
