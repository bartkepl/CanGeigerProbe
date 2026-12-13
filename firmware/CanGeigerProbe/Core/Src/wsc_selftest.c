/**
 * @file    wsc_selftest.c
 * @brief   Autotesty wewnetrzne — patrz wsc_selftest.h.
 *
 * Zrodlo: MPCC 351806e (bez zmian).
 */
#include "wsc_selftest.h"
#include "main.h"

extern uint32_t SystemCoreClock;

/* Obszar programu we Flash do CRC: od poczatku APLIKACJI (za bootloaderem
 * MPCC_BL @0x08000000..0x08003FFF) do strony NVM (wykluczamy strone konfiguracji
 * 127 @ 0x0803F800, bo zmienia sie przy SAVE_CONFIG). */
#define FLASH_PROG_BASE   0x08004000u
#define FLASH_PROG_END    0x0803F800u
#define FLASH_PROG_WORDS  ((FLASH_PROG_END - FLASH_PROG_BASE) / 4u)

/* SRAM2 (16 kB) — nieuzywana przez linker (RAM=SRAM1 48 kB), wiec mozemy ja
 * destrukcyjnie przetestowac w calosci. */
#ifndef SRAM2_BASE
#define SRAM2_BASE  0x10000000u
#endif
#define SRAM2_WORDS (16u * 1024u / 4u)

#define CRC_CHUNK_WORDS 4096u    /* ile slow CRC na jedno wywolanie okresowe */

static uint8_t  s_fail;          /* lepka maska usterek            */
static uint32_t s_crc_ref;       /* wzorcowa CRC obszaru programu  */
static uint32_t s_crc_pos;       /* pozycja przyrostowej CRC       */
static uint32_t s_ecc_corrected; /* licznik skorygowanych ECC 1-bit*/
static uint32_t s_scratch[64];   /* bufor testu marszowego SRAM1   */

/* --------------------------------------------------------------------------- */
/* Sprzetowa CRC32 (poly 0x04C11DB7, init 0xFFFFFFFF) nad zakresem slow.        */
static void crc_reset(void)
{
    __HAL_RCC_CRC_CLK_ENABLE();
    CRC->CR = CRC_CR_RESET;          /* reset rejestru + DR=0xFFFFFFFF */
}

static uint32_t crc_feed(uint32_t start_word, uint32_t nwords)
{
    const volatile uint32_t *p = (const volatile uint32_t *)(FLASH_PROG_BASE + start_word * 4u);
    for (uint32_t i = 0; i < nwords; ++i) {
        CRC->DR = p[i];
    }
    return CRC->DR;
}

static uint32_t flash_crc_full(void)
{
    crc_reset();
    return crc_feed(0u, FLASH_PROG_WORDS);
}

/* --------------------------------------------------------------------------- */
/* Test marszowy March C- (wykrywa stuck-at, transition, coupling). Destrukcyjny.*/
static bool march_test(volatile uint32_t *m, uint32_t n)
{
    for (uint32_t i = 0; i < n; ++i) { m[i] = 0u; }
    for (uint32_t i = 0; i < n; ++i) { if (m[i] != 0u) { return false; } m[i] = 0xFFFFFFFFu; }
    for (uint32_t i = 0; i < n; ++i) { if (m[i] != 0xFFFFFFFFu) { return false; } m[i] = 0u; }
    for (uint32_t i = n; i-- > 0u; )  { if (m[i] != 0u) { return false; } m[i] = 0xFFFFFFFFu; }
    for (uint32_t i = n; i-- > 0u; )  { if (m[i] != 0xFFFFFFFFu) { return false; } m[i] = 0u; }
    for (uint32_t i = 0; i < n; ++i) { if (m[i] != 0u) { return false; } }
    return true;     /* bufor pozostaje wyzerowany */
}

/* --------------------------------------------------------------------------- */
/* Sprawdzenie sciezki ALU/rejestrow wzorcami (operandy volatile -> bez foldingu).*/
static bool cpu_alu_ok(void)
{
    volatile uint32_t a = 0xA5A5A5A5u, b = 0x5A5A5A5Au, c = 0x12345678u;
    if ((a ^ b) != 0xFFFFFFFFu) { return false; }
    if ((a & b) != 0x00000000u) { return false; }
    if ((a | b) != 0xFFFFFFFFu) { return false; }
    if ((c << 4) != 0x23456780u) { return false; }
    if ((c >> 4) != 0x01234567u) { return false; }
    if ((uint32_t)(c + 0x11111111u) != 0x23456789u) { return false; }
    if ((uint32_t)(c * 3u) != 0x369D0368u) { return false; }
    return true;
}

/* Zegar rdzenia w oczekiwanym zakresie (MSI ~4 MHz, zakres 6). */
static bool clock_ok(void)
{
    return (SystemCoreClock >= 3600000u) && (SystemCoreClock <= 4400000u);
}

/* --------------------------------------------------------------------------- */
uint8_t wsc_selftest_post(void)
{
    s_fail = 0u;

    /* RAM: pelny March SRAM2 (nieuzywana) + bufor w SRAM1 */
    if (!march_test((volatile uint32_t *)SRAM2_BASE, SRAM2_WORDS)) { s_fail |= WSC_ST_RAM; }
    if (!march_test(s_scratch, sizeof(s_scratch) / sizeof(s_scratch[0]))) { s_fail |= WSC_ST_RAM; }

    /* FLASH: wzorcowa CRC obszaru programu */
    s_crc_ref = flash_crc_full();
    s_crc_pos = 0u;
    /* (brak osobnego oczekiwanego wzorca — POST ustala wzorzec; okresowe testy
     *  wykrywaja PoZNIEJSZA zmiane bitu we Flash. Sprzetowy ECC lapie 2-bit od razu.) */

    if (!cpu_alu_ok()) { s_fail |= WSC_ST_CPU; }
    if (!clock_ok())   { s_fail |= WSC_ST_CLOCK; }

    s_ecc_corrected = 0u;
    return s_fail;
}

void wsc_selftest_periodic(void)
{
    /* Przyrostowa weryfikacja CRC Flash (po kawalku, by nie blokowac petli). */
    if (s_crc_pos == 0u) { crc_reset(); }
    uint32_t remaining = FLASH_PROG_WORDS - s_crc_pos;
    uint32_t chunk = (remaining < CRC_CHUNK_WORDS) ? remaining : CRC_CHUNK_WORDS;
    uint32_t crc = crc_feed(s_crc_pos, chunk);
    s_crc_pos += chunk;
    if (s_crc_pos >= FLASH_PROG_WORDS) {
        if (crc != s_crc_ref) { s_fail |= WSC_ST_FLASH; }
        s_crc_pos = 0u;        /* nowy przebieg */
    }

    /* Ciagly test bufora RAM w SRAM1. */
    if (!march_test(s_scratch, sizeof(s_scratch) / sizeof(s_scratch[0]))) { s_fail |= WSC_ST_RAM; }

    /* Zlicz skorygowane bledy ECC Flash (1-bit) i skasuj flage. */
    if (FLASH->ECCR & FLASH_ECCR_ECCC) {
        if (s_ecc_corrected < 0xFFFFFFFFu) { s_ecc_corrected++; }
        FLASH->ECCR |= FLASH_ECCR_ECCC;    /* zapis 1 kasuje flage */
    }
}

uint8_t  wsc_selftest_fail(void)          { return s_fail; }
uint32_t wsc_selftest_flash_crc(void)     { return s_crc_ref; }
uint32_t wsc_selftest_ecc_corrected(void) { return s_ecc_corrected; }
