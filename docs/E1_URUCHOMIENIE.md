# E1 — Uruchomienie sprzętu

**Stan na: 2026-11-15** · Dotyczy: pierwszy egzemplarz płytki, bez
transformatora T1 i bez tuby G-M.

Procedura uruchomienia płytki od pierwszego zasilenia do aplikacji wgranej
przez bootloader CAN. Kolejność kroków jest celowa: każdy krok korzysta tylko
z elementów sprawdzonych wcześniej. Wyniki zapisywane są w
`docs/pomiary/E1.md` (tabela na końcu dokumentu) — wartość zmierzona, data,
przyrząd.

Kryterium zakończenia etapu (PLAN.md §7): ramki na magistrali, aplikacja
wgrana przez bootloader CAN, wyniki kroków 1–11 zapisane.

## Warunki wstępne

| Element | Stan wymagany |
|---|---|
| T1 (transformator flybacka) | **niezamontowany** — generator HV nie może wytworzyć napięcia |
| Tuba G-M i jej uchwyt | niezamontowane |
| BT1 (MS621FE-FL11E) | niezamontowane w pierwszym podejściu — VBAT układu IC8 zasilany z +3,3 V przez D27 + R46; RTC pracuje przy zasilaniu, bez podtrzymania po wyłączeniu (krok 6.7 po montażu BT1) |
| F1 (PTC) | wartość testowa 100 mA (docelowo 500 mA) |
| Zasilacz | laboratoryjny, ograniczenie prądu 30 mA, start od 12 V |
| Przyrządy | multimetr, oscyloskop (≥ 50 MHz), ST-LINK z Tag-Connect, adapter CAN hosta (CanSensorHub / `mpcan`), generator funkcyjny |
| Firmware | `CanGeigerProbe_BL` (bootloader 1.1) oraz obraz uruchomieniowy `releases/app-v0.0-build2` |
| Host | CanSensorHub z modułem CanGeigerProbe (typ 0x0004, bootloader 0x30) — zgłoszenie `CanSensorHub/.local/zgloszenia/2026-12-13-CanGeigerProbe-modul-w-hubie.md` |

**Diagnostyka wyłącznie przez magistralę** (jak w CanGnssNode). Obraz
uruchomieniowy `app-v0.0` nadaje tylko ramki CanBusCommon — zdarzenia,
telemetrię i odpowiedzi na komendy uniwersalne oraz własne z
`protocol/device.yaml`:

| Ramka | Zastosowanie w E1 |
|---|---|
| `BOOT`, `HEARTBEAT` | start, przyczyna resetu, `POST_MASK`, bit `LSE` |
| telemetria 0x12, 0x13, 0x0A, 0x0B co 2 s | `SUPPLY_VOLTAGE`, `SUPPLY_CURRENT`, `MCU_TEMP`, `VDDA`; kanały 0x40–0x43 z `VALID` = 0 |
| `GET_STATUS`, `GET_INFO`, `GET_CAPABILITIES` | `RTC_OK`, `LSE_ACTIVE`, `ADC_OK`; wersja 0.0 build 2; `CAPABILITIES` = 0x0000_0119 |
| `GET_TIME` / `SET_TIME` | MCP79410 |
| `GET_COUNTERS` / `CLEAR_COUNTERS` | `RX_FRAMES` (filtry), `TX_FRAMES` przy TXOK |
| `READ_RAW_COUNTS` (0x81, STREAM 8 B) | zliczenia LPTIM1 i czas od startu |
| `GET_HV_STATUS` (0x82, STREAM 8 B) | `STATE` = OFF, `HV_MEAS` z toru PA5 (0,1 V) |

Generator HV jest w obrazie E1 nieaktywny: TIM2 nie jest uruchamiany,
bramka Q1 trzymana nisko przez R7. Parametry mają wartości domyślne (bez
NVM). Każdy wgrany obraz trafia przed wgraniem do `releases/` z
`MANIFEST.txt`.

## 1. Kontrola przed zasileniem

1. Oględziny: zwarcia cyną, orientacja U1, IC1, U2, IC2, IC8, U701/U702, D7.
2. Rezystancje do GND (płytka bez zasilania, multimetr):

   | Węzeł | Oczekiwane |
   |---|---|
   | Vin (J1.1) | > 1 MΩ po ustaleniu (C20 się ładuje) |
   | +5 V | > 10 kΩ |
   | +3,3 V | > 1 kΩ |
   | CANH–CANL | > 10 kΩ — rezystancja wejściowa transceivera (terminacja wyłączona: R24 trzyma Q2 zamknięty) |

3. Węzeł HV (C15) — rezystancja do GND ≈ 1 GΩ (dzielnik R9+R10+R11).
   Zwykły multimetr pokaże przekroczenie zakresu (OL) — to wynik poprawny;
   odczyt poniżej ok. 50 MΩ oznacza upływ albo błędny element.
4. VBAT (IC8 pin 3) do GND: > 1 MΩ (bez BT1).

## 2. Pierwsze zasilenie

1. Vin = 12 V, ograniczenie 30 mA. Prąd spoczynkowy pustego MCU (pamięć flash
   czysta) zapisać jako odniesienie.
2. Napięcia: +5 V = 4,94 V ± 2 % (dzielnik FB 1M/187k), +3,3 V = 3,30 V ± 2 %.
3. Tętnienie +5 V oscyloskopem (Burst Mode LT8606) — zapisać amplitudę
   i częstotliwość paczek.
4. Zakres Vin: zmniejszać Vin do chwili zaniku +5 V i zwiększać do 32 V.
   Start i praca od 7 V wymagane (próg EN/UV — PLAN.md §2 projektu
   sprzętowego).
5. Odwrotna polaryzacja (krótko, ograniczenie 30 mA): brak prądu, brak
   uszkodzeń (D7).

## 3. SWD i opcje

1. ST-LINK przez Tag-Connect: odczyt identyfikatora (STM32L43x/44x,
   DEV_ID 0x435), rozmiar flash 256 KB.
2. Option bytes: RDP Level 0; `nBOOT0`/`nSWBOOT0` tak, by start następował
   z flash (PH3 z R17 do GND); `nRST_STOP`/`nRST_STDBY` bez zmian; IWDG
   programowy (`IWDG_SW` = 1). Zapisać odczytane wartości.
3. Masowe kasowanie.
4. Na fabrycznie czystym STM32L4 po pierwszym zapisie start nadal prowadzi do
   pamięci systemowej (flaga `PEMPTY`, FLASH_SR bit 17 — doświadczenie
   CanGnssNode). Po wgraniu bootloadera wyłączyć i włączyć zasilanie; sam
   reset nie wystarcza.
5. Programator Uniprog (FT232H, OpenOCD `UniProg/fw/openocd/uniprog-swd.cfg`
   + `target/stm32l4x.cfg`): pewne połączenie dopiero przy `adapter speed 100`
   (przy 4000 i 400 kHz zrywane odczyty pamięci); zapis bez dodatkowego
   resetu: `init; halt; flash write_image erase <elf>; verify_image <elf>;
   reset run`.

## 4. Bootloader i magistrala

1. Wgrać `CanGeigerProbe_BL` przez SWD (od `0x08000000`).
2. Bez aplikacji bootloader pozostaje aktywny: `CAN_S` (PA9) niski, terminacja
   (PA10) wysoka. Zmierzyć CANH–CANL bez zasilania magistrali: ≈ 120 Ω
   (2 × 59 Ω + Ron PhotoMOS).
3. Podłączyć do magistrali z hostem (sama sonda + host, potem z MPSWP i MPCC).
   Retransmisja jest włączona (CanBusCommon ADR 0008): bez węzła
   potwierdzającego (host odłączony) ramka bez ACK powtarzana jest bez
   przerwy, a TEC dochodzi do stanu error-passive — na oscyloskopie ciąg
   identycznych ramek. To zachowanie oczekiwane, nie usterka.
   Host: `HELLO` na adres 0x30 — odpowiedź z `BL_VER` 1.1, `DEVICE_TYPE`
   0x0004, `NODE_ID` 0x30, `APP_VALID` = 0.
4. Oscyloskopem: poziomy CANH/CANL (recesywny ≈ 2,5 V, dominujący ≈ 3,5/1,5 V),
   czas bitu 2 µs, punkt próbkowania zgodny z innymi węzłami (brak ramek
   błędów w liczniku hosta).

## 5. Aplikacja przez bootloader CAN

1. Wgrać obraz uruchomieniowy narzędziem hosta przez bootloader (nie SWD):
   `ERASE`, `PROG_*`, `VERIFY`, `GO`.
   Pierwsze wgranie bez komendy wejścia do bootloadera (aplikacji jeszcze
   nie ma — bootloader czeka sam).
2. Po `GO`: zdarzenie `BOOT` (źródło 0x00) z `RESET_CAUSE` zawierającym
   `SOFT`, `PROTO_VERSION` = 1, `POST_MASK` = 0 (test SRAM2 i CRC obrazu
   względem metadanych bootloadera zaliczone); `HEARTBEAT` co 10 s.
3. `GET_INFO`: wersja 0.0, build 2, węzeł 0x30, `DEVICE_TYPE` 0x0004,
   profil 2, `CAPABILITIES` = 0x0000_0119 (TELEMETRY, RTC, BOOTLOADER,
   COUNTERS — wyłącznie zdolności obrazu E1).
4. `ENTER_BOOTLOADER` (bajt `0xB0`) z aplikacji — powrót do bootloadera
   i ponowne wgranie tego samego obrazu. Ten krok potwierdza całą drogę
   aktualizacji bez SWD.
5. Okno „knock”: wyłączenie zasilania, `HELLO` wysyłane w pętli podczas
   włączenia — bootloader zostaje w trybie programowania.

## 6. MCP79410 i zegar LSE z wyjścia MFP

1. `GET_STATUS`: bit `RTC_OK` — MCP79410 odpowiada na I2C (0x6F),
   oscylator wystartowany (`ST`), wyjście MFP 32,768 kHz (`SQWEN`, RS = 11).
   `I2C_ERR` w `GET_COUNTERS` = 0.
2. `SET_TIME`, po minucie `GET_TIME`: różnica ≤ 1 s. Pamięć SRAM i EEPROM
   (0x57) — od E2/E5.
3. PC14 oscyloskopem przy R18 = 10 kΩ: zbocze narastające (open-drain +
   R18 + pojemność), wypełnienie, amplituda. Zapisać czas narastania 10–90 %.
4. LSE w trybie bypass: bit `LSE_ACTIVE` w `GET_STATUS` i bit `LSE`
   w `HEARTBEAT` (`LSERDY` w czasie < 1 s, autotrim MSI włączony). Przy braku
   sygnału obraz zostaje na samym MSI i bity są zerami.
5. Autotrim MSI (`MSIPLLEN`): odchyłka MSI względem LSE — pomiar timerem
   taktowanym MSI przez okno 1 s z LSE (oczekiwane < 0,1 %).
6. **Próby R18** (ADR 0002): 10 kΩ → 47 kΩ → 100 kΩ. Dla każdej wartości:
   czas narastania na PC14, stabilność `LSERDY` w ciągu 10 min, odchyłka MSI,
   prąd całkowity węzła. Wybrać największą wartość, przy której LSE pracuje
   stabilnie; wynik dopisać do ADR 0002.
7. **Po montażu BT1:** napięcie ładowania na VBAT (oczekiwane ok. 3,0 V —
   +3,3 V minus spadek na BAT54J; MS621FE dopuszcza ładowanie 2,8–3,1 V),
   prąd ładowania przez R46; bit `VBATEN` włączony; zanik zasilania na
   ≥ 1 min — czas biegnie dalej, flaga `PWRFAIL` i znaczniki czasu zaniku
   odczytane, zawartość SRAM zachowana. Bez BT1 VBAT przy zasilaniu ≈ 3,0–3,3 V.

## 7. Tory ADC

Wszystkie odczyty z oversamplingiem 16× (pełna skala 16380), przeliczone
ratiometrycznie względem VREFINT, współczynniki nominalne (kalibracja `CAL_*`
od E2). Odczyt: telemetria albo `READ_AVG`.

| Tor | Sprawdzenie | Oczekiwane |
|---|---|---|
| VREFINT → VDDA | porównanie z multimetrem na +3,3 V | ± 1 % |
| Temperatura MCU | kalibracja fabryczna TS_CAL1/TS_CAL2 | ± 3 °C względem otoczenia |
| VIN_SENSE (PA6) | Vin = 7, 12, 24, 32 V względem multimetru | błąd < 2 % przed kalibracją; wyznaczyć `CAL_VIN_C0/C1` |
| I_SENS (PA7) | `EN_I_SENS` = 0: offset; = 1: porównanie z amperomierzem szeregowym przy kilku obciążeniach | ok. 2 µA na działkę; wyznaczyć `CAL_ISENS_C0/C1` |
| I_SENS — ustalenie | odczyty co 0,1 ms po włączeniu `EN_I_SENS` | stała τ = 100 µs, ustalenie ≤ 0,5 ms (ADR 0002) |
| HV_meas (PA5) | `GET_HV_STATUS` → `HV_MEAS` (0,1 V). Bez T1: ≈ 0; podanie 0,1–0,5 V przez rezystor 10 kΩ na PA5 | `HV_MEAS` = U × 1001 (np. 0,4 V → 400,4 V = 4004); liniowość toru; D3 nie przewodzi poniżej 3,3 V |

## 8. Magistrala z innymi węzłami

1. Sonda na magistrali z MPSWP i MPCC: brak ramek błędów, liczniki TEC/REC
   bliskie zeru po 10 min.
2. Terminacja: parametr `CAN_TERMINATION` 0/1 — CANH–CANL w obu stanach
   (zmiana o 120 Ω).
3. Filtry sprzętowe (ADR 0002): `CLEAR_COUNTERS`, minuta ruchu innych węzłów,
   `GET_COUNTERS` — `RX_FRAMES` rośnie tylko o zapytania do 0x30
   i rozgłoszenia (np. `PING` na 0xFF), nie o telemetrię MPSWP/MPCC.

## 9. Tor zliczania — sprawdzenie wstępne

Pełne badanie należy do E3. Tu tylko potwierdzenie, że tor działa:

1. DAC1 kanał 1 = 2,4 V (`COMP_THRESHOLD` domyślny, przeliczany względem
   zmierzonego VDDA) — wewnętrzny, pomiar pośredni przez zachowanie
   komparatora.
2. Bez sygnału: dwa odczyty `READ_RAW_COUNTS` co 60 s — `COUNTS` stałe.
3. Generator funkcyjny przez 10 kΩ na węzeł SIGNAL (za C19): prostokąt
   3,3 V → 1,4 V (amplituda impulsu z tuby), impulsy 50 µs, 10 Hz. Przyrost
   `COUNTS` / przyrost `ELAPSED_MS` = 10 impulsów/s.
4. Polaryzacja COMP1 (Inverted): generator wyłączony, SIGNAL przełączany
   ręcznie napięciem stałym. 3,3 V → 1,4 V: `COUNTS` + 1 (zbocze narastające
   wyjścia na początku impulsu); 1,4 V → 3,3 V: bez zmiany. Odwrotny wynik
   oznacza polaryzację Non-inverted.

## 10. Bramka klucza flybacka (bez T1)

1. PA2 i bramka Q1 (za R6) w stanie niskim przez cały czas: w bootloaderze,
   po starcie aplikacji, podczas resetu i `ENTER_BOOTLOADER`.
2. Serie impulsów z DMA TIM2_UP (liczba, szerokość, powrót do zera, reset
   w trakcie serii) — obraz E1 nie uruchamia TIM2; badanie przeniesione do
   E4 krok 2, gdzie powstaje moduł HV z ograniczeniami ADR 0003.

## 11. Pobór prądu

Pomiar amperomierzem zasilacza i torem INA186, Vin = 12 V i 24 V:

| Stan | Oczekiwane (ADR 0002) |
|---|---|
| Aplikacja, nasłuch, `WFI`, terminacja wyłączona | do ustalenia — wartość odniesienia dla E2–E7 |
| jw., terminacja włączona | + ok. 4 mA (LED PhotoMOS) |
| Nadawanie telemetrii co 1 s | szczyty do ok. 20 mA przy 7 V |
| Bootloader | do ustalenia |

Pomiary wyłącznie z węzłem potwierdzającym na magistrali — bez ACK
retransmisja nadaje bez przerwy i pobór odpowiada ciągłemu nadawaniu.

## Zapis wyników — `docs/pomiary/E1.md`

| Krok | Wielkość | Oczekiwane | Zmierzone | Przyrząd | Data | Uwagi |
|---|---|---|---|---|---|---|
| 2.2 | +5 V | 4,94 V | | | | |
| … | | | | | | |

Rozbieżności z oczekiwaniami trafiają do PLAN.md §9 albo — gdy zmieniają
decyzję — do ADR.
