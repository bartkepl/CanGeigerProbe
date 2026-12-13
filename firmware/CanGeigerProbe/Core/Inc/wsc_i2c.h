/**
 * @file    wsc_i2c.h
 * @brief   Nieblokujacy menedzer magistrali I2C (kolejka transakcji, DMA).
 *
 * Jedna magistrala, wielu klientow. Transakcje sa kolejkowane i wykonywane po
 * kolei; zakonczenie sygnalizuje callback (z kontekstu przerwania I2C/DMA).
 *
 * WYMAGANIA CubeMX (do wlaczenia przez uzytkownika):
 *   - I2C1 event interrupt (I2C1_EV_IRQn) ON
 *   - I2C1 error interrupt (I2C1_ER_IRQn) ON
 *   (kanaly DMA I2C1_RX/TX i ich przerwania sa juz wlaczone)
 *
 * Zrodlo: MPCC 351806e. Zmiany bazy wspolnej (CanGeigerProbe, CanGnssNode):
 *   - piny SCL/SDA do odzysku magistrali podawane w wsc_i2c_init (MPCC mial
 *     na stale PA9/PA10),
 *   - wsc_i2c_report(): transakcje blokujace HAL (np. wsc_mcp79410) wliczane do
 *     bledow i wyzwalajace odzysk po kolejnych niepowodzeniach,
 *   - wsc_i2c_clear_counters() dla CLEAR_COUNTERS.
 */
#ifndef WSC_I2C_H
#define WSC_I2C_H

#include "main.h"
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    WSC_I2C_WRITE,        /* master transmit: wbuf[wlen]                       */
    WSC_I2C_READ,         /* master receive:  rbuf[rlen]                       */
    WSC_I2C_WRITEREAD     /* zapis rejestru wbuf[wlen] (1-2 B) + odczyt rbuf   */
} wsc_i2c_op_t;

typedef void (*wsc_i2c_cb_t)(void *ctx, bool ok);

typedef struct {
    uint16_t      addr7;  /* 7-bitowy adres ukladu                            */
    wsc_i2c_op_t  op;
    const uint8_t *wbuf;
    uint16_t      wlen;
    uint8_t       *rbuf;
    uint16_t      rlen;
    wsc_i2c_cb_t  cb;     /* moze byc NULL                                    */
    void          *ctx;
} wsc_i2c_xfer_t;

/** Piny magistrali (do odzysku 9x SCL); port + maska pinu HAL. */
typedef struct {
    GPIO_TypeDef *scl_port;
    uint16_t      scl_pin;
    GPIO_TypeDef *sda_port;
    uint16_t      sda_pin;
} wsc_i2c_pins_t;

void wsc_i2c_init(I2C_HandleTypeDef *hi2c, const wsc_i2c_pins_t *pins);

/** Kolejkuje transakcje (kopiuje deskryptor; bufory musza zyc do callbacku). */
bool wsc_i2c_submit(const wsc_i2c_xfer_t *xfer);

/** true gdy magistrala bezczynna i kolejka pusta. */
bool wsc_i2c_idle(void);

/** Diagnostyka: liczba bledow magistrali. */
uint32_t wsc_i2c_errors(void);

/** Wykrywa zawieszony transfer i odzyskuje magistrale (9x SCL + reinit). Wolac okresowo. */
void wsc_i2c_health(uint32_t now_ms);

/** Liczba odzyskow magistrali. */
uint32_t wsc_i2c_recover_count(void);

/** true (jednorazowo) po odzysku — do wyslania EVENT BUS_RECOVERED. */
bool wsc_i2c_take_recovered(void);

/** Wynik transakcji blokujacej wykonanej poza kolejka (HAL_I2C_Mem_*): blad
 *  zwieksza licznik bledow; WSC_I2C_BLOCKING_FAILS kolejnych bledow -> odzysk
 *  magistrali. Wolac tylko z petli glownej, gdy wsc_i2c_idle(). */
void wsc_i2c_report(bool ok);

/** Zerowanie licznikow bledow i odzyskow (CLEAR_COUNTERS). */
void wsc_i2c_clear_counters(void);

#ifdef __cplusplus
}
#endif

#endif /* WSC_I2C_H */
