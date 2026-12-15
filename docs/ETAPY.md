# Etapy E2–E7 — zakres prac

**Stan na: 2026-11-15** · Uzupełnienie tabeli etapów z PLAN.md §7: pakiety
prac, kolejność, badania i kryteria każdego etapu. Procedurę E1 opisuje
[E1_URUCHOMIENIE.md](E1_URUCHOMIENIE.md).

Zasady wspólne dla wszystkich etapów:

- każdy obraz wgrany na sprzęt trafia przed wgraniem do `releases/`
  z `MANIFEST.txt`; po E1 wgrywanie wyłącznie przez bootloader CAN;
- każda zmiana `device.yaml` — `build_revision` + 1, generacja, walidator
  ekosystemu; zdolność deklarowana dopiero z implementacją;
- wyniki pomiarów w `docs/pomiary/E<n>.md`; decyzje — ADR.

## E2 — Warstwa wspólna

Przeniesienie modułów firmware węzła MPCC i dopasowanie do sondy.

| Moduł (MPCC) | Zakres w sondzie |
|---|---|
| `wsc_sched` | bez zmian — scheduler kooperacyjny |
| `wsc_can` | logika nadawania jak w MPCC (`send_wait`, `TX_DROPPED`); filtry sprzętowe `NODE` ∈ {własny, 0xFF} (ADR 0002), przeładowanie po zmianie `NODE_ID`; **`TX_FRAMES` liczone przy zakończeniu nadania z `TXOK` = 1** (przerwanie CAN1_TX), a nie przy zleceniu — dopuszczone przez CanBusCommon ADR 0008 p. 4, daje licznik rzeczywiście nadanych ramek przy włączonej retransmisji |
| `wsc_clock` | LSE bypass z MFP, autotrim MSI, praca awaryjna na samym MSI |
| `wsc_i2c`, `wsc_mcp79410` | bez zmian; dodatkowo odczyt/zapis SRAM (dawka skumulowana, E5) |
| `wsc_nvm_flash`, `wsc_config` | strona NVM `0x0803F800`; tablica parametrów z `protocol_gen` |
| `wsc_safety`, `wsc_selftest`, `wsc_watchdog` | bez zmian; maska POST zgodna z `BOOT.POST_MASK` w `device.yaml` |
| `wsc_adc` | skan na żądanie z DMA Normal zamiast ciągłego (ADR 0002); kanały IN10–IN12, VREFINT, TEMP |
| `wsc_status`, `wsc_app` | dyspozytor komend i zdarzeń, liczniki, wykrywanie konfliktu adresu |
| `wsc_oled`, `wsc_ui`, `wsc_font`, `wsc_pcf8574`, `wsc_afe`, `wsc_sensors`, `drv_sensors` | **nie przenoszone** — sprzęt MPCC |

Elementy nowe względem MPCC (rewizja 2.1):

- odbiorca wspólnej osi czasu poziomu 1 (PLAN.md §4): reguła wyboru źródła,
  `UNIX` + `MS` odniesione do licznika milisekund, zapis sekund MCP79410 na
  pełnej sekundzie, `TIME_SOURCE`/`TIME_AGE_S` w 13-bajtowym
  `GET_STATUS_EXT`, `HEARTBEAT.FLAGS.TIME_SYNCED`, `GET_TIME`/`SET_TIME`
  binarnie;
- kanały i czujniki sondy: `SUPPLY_VOLTAGE`, `SUPPLY_CURRENT` (impulsowe
  włączanie INA186), `MCU_TEMP`, `VDDA`; kanały radiometryczne z `VALID` = 0.

Kolejność: scheduler, zegary, CAN i protokół uniwersalny → NVM i parametry →
bezpieczeństwo, autotest, IWDG → ADC i kanały → czas.

Źródłem modułów jest MPCC w commicie `351806e`; MPSWP jest wzorcem procedur
i badań. Pliki `wsc_*` bazy są identyczne z CanGnssNode (PLAN.md §10).
Kroki — każdy kończy się obrazem w `releases/` (`build_revision` + 1)
i aktualizacją zgłoszenia modułu sondy w skrzynce CanSensorHub:

| Krok | Zakres | Zdolności dodane |
|---|---|---|
| 2.1 | obraz E1 (`app-v0.0-build2`): BOOT, HEARTBEAT, telemetria zasilania, komendy uniwersalne, liczniki, `READ_RAW_COUNTS`, `GET_HV_STATUS` — **wykonany 2026-12-13** | `0x119` |
| 2.2 | parametry z NVM (`wsc_config`, `wsc_nvm_flash`), `READ/WRITE_PARAM` z `CAL_LOCK` i `CONFIG_CHANGED`, `SAVE_CONFIG`, `LOAD_DEFAULTS`, `LIST_PARAMS`, `LIST_CHANNELS` — **wykonany 2026-12-13** (`app-v0.0-build3`) | `0x5DD` |
| 2.3 | architektura: `wsc_sched`, `wsc_status` (obraz stanu, zbocze `CRITICAL_ALARM`), `wsc_i2c` (DMA, odzyskiwanie magistrali → `ERR.I2C_RECOVERED`); `node_app` rozdzielony na dyspozytor i moduły; bez zmian ramek — **wykonany 2026-12-13** (`93b1405`, build 4, bez wydania) | — |
| 2.4 | niezawodność: `wsc_safety` (obsługa wyjątków, rekord `.noinit`, licznik startów, ostatni błąd, pętla resetów, PVD `VDD_LOW`, znacznik stosu), `wsc_selftest` (POST RAM, CRC flash na starcie i okresowo, CPU, zegar; `SELF_TEST`), `wsc_watchdog` (IWDG ok. 2 s, odświeżanie także w `send_wait`); pola `BOOT` i `HEARTBEAT.FLAGS` z rzeczywistych źródeł; `GET_STATUS_EXT` 13 B; HV wyłączane przy każdym błędzie (reset → PA2 w stanie wysokiej impedancji, R7 trzyma bramkę nisko) — **wykonany 2026-12-13** (`app-v0.0-build5`), sprawdzenie na sprzęcie w toku | `STATUS_EXT`, `SELF_TEST` → `0x27DD` |
| 2.5 | czujniki: `LIST_SENSORS`, `READ_SENSOR` (6 B) dla `SUPPLY_MON`, `MCU`, `HV_MONITOR`; `CAL_*` c0 + c1·x i `CAL_POINT` liczony w węźle, `CAL_DATE` ([ADR 0004](adr/0004-kalibracja-torow-mcu.md)); filtr IQM na serii 16 skanów; `MEASURE_PERIOD` — **wykonany 2026-12-13** (`app-v0.0-build6`). Impulsowe włączanie INA186 czeka na pomiar E1 krok 7 (INA186 włączony na stałe) | `SENSORS` → `0x27DF` |
| 2.5a | przejście na rewizję 2.2 i wspólną bazę firmware CanBusCommon (ADR 0010, 0011): `CAL_POINT` 0x83 → 0x23 (`wsc_cal`, odpowiedź z `SPREAD`), `CAL_DATE` 0x38 → 0x0D, `calibration_channels`, okno CAL_POINT = 8 pełnych pomiarów bez nasycenia, para A/B wygasa po 600 s; `wsc_*` z `common/firmware`, `wsc_port.h`; POST CRC względem metadanych BL w `wsc_selftest` — **wykonany 2026-12-14** (`app-v0.0-build7`, app_len 34952, CRC 0xE94031BF) | `CAL_POINT` → `0x4027DF` |
| 2.6 | odbiorca osi czasu poziomu 1 (CanBusCommon ADR 0007) na `wsc_timesync`: reguła wyboru źródła, `TIME_SOURCE`/`TIME_AGE_S` w `GET_STATUS_EXT`, `ERR2.TIME_UNSYNCED` ⇔ `TIME_SOURCE` = 0xFF, bit `TIME_SYNCED` w HEARTBEAT, zapis MCP79410 na pełnej sekundzie (przy zajętej kolejce I2C zapis pominięty, następna ramka źródła zapisze) — **wykonany 2026-12-14** (`app-v0.0-build8`, app_len 36128, CRC 0x34A84245). Badanie z Hubem jako źródłem (ARG 0xFE), później z CanGnssNode — na sprzęcie | `TIME_SYNC` |
| 2.7 | konflikt adresu: PING na własny adres po starcie i po zmianie `NODE_ID`, telemetria czeka 250 ms; konfliktem jest każda odebrana ramka inna niż REQUEST z własnym `NODE` (także później, nie tylko w oknie). Zdarzenie `ADDR_CONFLICT` (raz), `ERR2.ADDR_CONFLICT`, telemetria wstrzymana, REQUEST działa; adres zmienia tylko operator — **wykonany 2026-12-14** (`app-v0.0-build8`, app_len 36128, CRC 0x34A84245) | `ADDR_CONFLICT_DETECT` |
| 2.8 | taktowanie bitu CAN aplikacji BS1 5 / BS2 2 / SJW 2 (ADR 0009 CanBusCommon) wymuszane w `node_app.c` (`can_bit_timing`) przed `HAL_CAN_Start`, niezależnie od `.ioc` (jak `bl_can.c`); `.ioc` aplikacji ma nadal 6/1/1 — do wyrównania w CubeMX przy najbliższej regeneracji. Przegląd `LOW_POWER`: `WFI` po każdym obiegu pętli, budzi SysTick 1 ms, CAN, DMA ADC; opóźnienie obsługi ≤ 1 ms, odczyt LPTIM1 co ≤ 1 ms zachowany — bez zmian w kodzie; dalsze oszczędności (wyłączenie zegarów nieużywanych peryferiów w Sleep, `FLASH_ACR_SLEEP_PD`) dopiero po pomiarze prądu w E1 — **wykonany 2026-12-14** (`app-v0.0-build8`, app_len 36128, CRC 0x34A84245) | — |
| 2.9a | tryb „sam na magistrali” ([ADR 0005](adr/0005-wezel-sam-na-magistrali.md), ADR 0013 CanBusCommon): brak ACK w stanie error-passive → anulowanie skrzynek i zaległości, sonda = HEARTBEAT co `HEARTBEAT_PERIOD`, telemetria nienadawana (SEQ rośnie), HEARTBEAT po powrocie; podmoduł `common` `86880b8`, canconf 1.3.0 — **wykonany 2026-12-15** (`app-v0.0-build9`) | — |
| 2.9b | rewizja 2.3 i nowa struktura CanBusCommon (ADR 0012: realizacja STM32L4 w `common/platforms/st/stm32l4/`): foldery połączone aplikacji i bootloadera, regeneracja (`base_hash` `bcdd836c933aa769`, tylko komentarze), podmoduł `75aa8ec`, canconf 1.3.1. Obraz różni się od build 10 wyłącznie bajtem `BUILD_REVISION`; bootloader z nowej ścieżki bajtowo identyczny ze starą (bez nowego wydania BL) — **wykonany 2026-12-15** (`app-v0.1-build11`) | — |
| 2.9 | przegląd ręczny `CONFORMANCE.md` — **wykonany 2026-12-14**, [ZGODNOSC.md](ZGODNOSC.md); na sprzęcie: `canconf` 1.3.0 poziom `full` (raport do ZGODNOSC.md; od podmodułu `531117b` canconf 1.3.1 — CHN-005 porównuje READ_AVG z telemetrią wokół odczytu), procedura odbiorcza (lista niżej), potem wydanie `app-v0.1` — **canconf 1.3.0 `full` na build 9: 0 FAIL (2026-12-14, ZGODNOSC.md przebieg 2); `app-v0.1` wydany 2026-12-15 (`app-v0.1-build10`)** | — |

Wymagania wobec hostów (moduł sondy, Hub jako źródło czasu) idą zgłoszeniami
do skrzynki `CanSensorHub/.local/zgloszenia/`.

Badanie: `canconf` 1.3.0 poziom `full` na magistrali z MPSWP i MPCC,
w tym grupa `SYN` z wzorcem czasu symulowanym przez host.

Lista odbiorcza (na sprzęcie). Decyzja operatora 2026-12-15: `app-v0.1`
wydany po 0 FAIL w canconf; punkty otwarte zostają dopisane po badaniach.
Obraz badań przed E3: **`app-v0.1-build11`**. Najpierw powtórka
`canconf` 1.3.1 `full` (z `CAL_LOCK` = 0 dla `CAL-004`, oczekiwany werdykt
ZGODNY bez zastrzeżeń), potem punkty otwarte.

| Punkt | Stan |
|---|---|
| 1–4 | potwierdzone w zakresie raportu canconf (build 9): `GET_INFO`, CAPABILITIES, POST/BOOT, `SELF_TEST`, `GET_STATUS_EXT`. Otwarte: brak samoczynnych resetów przez ≥ 10 min |
| 5 | otwarty: czas z Huba |
| 6 | otwarty: konflikt adresu z drugim węzłem |
| 7 | otwarty: punkt próbkowania, praca z MPSWP i MPCC |
| 8 | otwarty: `CAL_POINT` z HP 34401A; przy okazji canconf 1.3.1 `full` z `CAL_LOCK` = 0 (`CAL-004`, oczekiwany werdykt ZGODNY bez zastrzeżeń) |
| 9 | **OK 2026-12-15** (operator): prąd sondy samej na magistrali nie rośnie jak w build 8 |

Treść punktów:

1. Pierwszy start: konfiguracja domyślna (zmiana układu parametrów od build 7).
2. `GET_INFO`: `CAPABILITIES` = 0x004037FF, build_revision 9 (CAPABILITIES potwierdzone canconf 2026-12-14 na build 8).
3. BOOT: `POST_MASK` = 0, `LAST_FAULT` = 0; `RESET` zwiększa `BOOT_COUNT`
   i ustawia `SOFT`; brak samoczynnych resetów (IWDG) przez ≥ 10 min.
4. `SELF_TEST` = 0; `GET_STATUS_EXT` 13 B: `TIME_SOURCE` = 0xFF,
   `TIME_AGE_S` = 0xFFFF, `ERR2.TIME_UNSYNCED` = 1 przed synchronizacją.
5. Hub nadaje `SET_TIME_SYNC` (ARG 0xFE): brak odpowiedzi węzła;
   `TIME_SOURCE` = 0xFE, `TIME_AGE_S` rośnie od 0, `TIME_UNSYNCED` = 0,
   HEARTBEAT z `TIME_SYNCED`; `GET_TIME` zgodny z hostem co do sekundy.
6. Konflikt adresu: drugi węzeł (np. MPCC) przestawiony na 0x30 albo sonda
   na adres MPCC → `ADDR_CONFLICT` raz, telemetria ustaje, `GET_STATUS_EXT`
   z `ERR2.ADDR_CONFLICT`, sonda nadal odpowiada; `WRITE_PARAM` `NODE_ID`
   na wolny adres → telemetria wraca.
7. Taktowanie bitu: oscyloskop/analizator — punkt próbkowania 75 %
   (BS1 5 / BS2 2); praca z MPSWP i MPCC bez błędów (`GET_COUNTERS`).
8. `CAL_POINT` A/B dla `SUPPLY_VOLTAGE` z HP 34401A (kreator Huba),
   weryfikacja w trzecim punkcie wg ADR 0004.
9. Tryb „sam” ([ADR 0005](adr/0005-wezel-sam-na-magistrali.md)): sonda sama
   na magistrali ok. 3 mA bez wahań (build 8: > 12 mA). Po podłączeniu Huba
   HEARTBEAT w ≤ `HEARTBEAT_PERIOD`, pierwsze ramki bieżące (bez paczki
   starych), luka SEQ; `GET_COUNTERS` `TX_DROPPED` rośnie w trybie.

Przegląd ręczny `CONFORMANCE.md` (CanBusCommon): [ZGODNOSC.md](ZGODNOSC.md).

Kryterium: 0 FAIL, lista kontrolna przeglądu ręcznego odhaczona, obraz
`app-v0.1` w `releases/` — **spełnione 2026-12-15** poza punktami otwartymi
listy odbiorczej (wyżej), które zostaną dopisane po badaniach.

## E3 — Tor zliczania

| Pakiet | Zakres |
|---|---|
| Polaryzacja komparatora | COMP1 Output Polarity = **Inverted** (ustawione w `.ioc`): spoczynek niski, impuls wysoki. Blanking wymusza stan niski, więc przy polaryzacji odwrotnej nie tworzy zboczy, a LPTIM liczy zbocze narastające na początku impulsu |
| Licznik 32-bitowy | LPTIM1 ARR 0xFFFF, przerwanie ARRM zwiększa starsze słowo; odczyt spójny (podwójny odczyt CNT, zgodnie z RM0394). Flaga ARRM ustawia się przy CNT = ARR — jedno zbocze przed zawinięciem — co odczyt musi uwzględnić. Obraz E1 liczy starsze słowo programowo z przyrostów CNT (`gm_count.c`) |
| Próg | `COMP_THRESHOLD` (mV) → DAC1 względem zmierzonego VDDA |
| CPM | okno przesuwne z sekundowych przyrostów; `AVG_MODE` stałe/adaptacyjne, `AVG_WINDOW_S` |
| Korekcja czasu martwego | n = m / (1 − m·τ), τ = `CAL_DEAD_TIME_US` |
| `READ_RAW_COUNTS` | zliczenia i czas od startu z podstawy LSE |
| `RADIOMETRY` | deklaracja zdolności w `device.yaml` |

Badanie generatorem impulsów na węźle SIGNAL (amplituda 3,3 V → 1,4 V, czas
impulsu 50–200 µs):

1. częstotliwości 0,1 Hz – 10 kHz: zgodność liczby zliczeń z zadaną;
2. próg: przemiatanie `COMP_THRESHOLD`, wyznaczenie okna poprawnej detekcji;
3. impulsy krótsze niż filtr LPTIM (< 2 µs) — odrzucane;
4. odczyt `READ_RAW_COUNTS` przez host — czestość zgodna z generatorem.

Kryterium: błąd < 0,1 % do 10 kCPS (bez korekcji czasu martwego),
telemetria rejestrowana przez CanSensorLoggerPi bez zmian w rejestratorze.

## E4 — Generator HV

Wymaga transformatora T1. Mechanizmy bezpieczeństwa — ADR 0003.

**Bezpieczeństwo pracy:** C15 (100 nF/1 kV) rozładowuje się przez dzielnik
1 GΩ ze stałą czasową ok. 100 s. Przed dotknięciem sekcji HV — rozładowanie
przez rezystor 10 MΩ/1 kV na izolowanym uchwycie i pomiar sondą HV.

| Krok | Zakres |
|---|---|
| 1. Transformator | pomiar Lp (oczek. 75 µH), przekładni (1:30), indukcyjności rozproszenia; sprawdzenie kropek |
| 2. Pętla otwarta | tuba odłączona, obciążenie zastępcze; pojedyncze serie N impulsów o rosnącym czasie przewodzenia; przyrost HV na serię, Vds na Q1 (clamp ok. 20 V), prąd szczytowy (nasycenie rdzenia) |
| 3. Stałe ADR 0003 | limit wkompilowany, budżet impulsów, N i tolerancja przyrostu, granice czasu przewodzenia — uzupełnienie ADR 0003; parametr czasu przewodzenia dopisany do `device.yaml` |
| 4. Pętla zamknięta | bang-bang z odczytem HV, łagodny start, `HV_SETPOINT`, `HV_MIN`, `HV_MAX`, `GET_HV_STATUS` |
| 5. Badania zabezpieczeń | przerwany dzielnik (symulowany odłączeniem R11 przez przełącznik — odczyt zero) → `NO_RISE`; zwarcie wyjścia przez 10 MΩ → `NO_RISE`/`UNDERVOLTAGE`; nastawa ponad limit → odrzucona; zawieszenie pętli → IWDG, bramka niska |
| 6. Blanking | HV włączone, tuba odłączona, próg roboczy: zero zliczeń przez 10 min. Sprawdzenie zakłóceń przy wyłączeniu klucza (PLAN.md §9) |
| 7. Jakość HV | tętnienie, stabilność w funkcji Vin 7–32 V i obciążenia (symulowana częstość zliczeń) |
| 8. Pobór | prąd węzła w funkcji częstości zliczeń |

Kryterium: HV dla STS-5 stabilne w ± 1 %, wszystkie badania kroku 5 i 6
zaliczone.

## E5 — Tuba i dozymetria

| Pakiet | Zakres |
|---|---|
| Plateau | STS-5 z R12 = 4,7 MΩ: HV 340–480 V co 10 V, źródło kontrolne albo tło z odpowiednio długim czasem zliczania (błąd statystyczny ≤ 3 %); narzędzie hosta z E6 albo skrypt na `tools/protocol_gen.py` |
| Nastawa | początek plateau + ok. 1/3 jego długości; zapis `HV_SETPOINT`, `HV_MIN`, `HV_MAX` |
| Próg | przemiatanie `COMP_THRESHOLD` przy nastawie roboczej — najniższy próg bez zliczeń szumu |
| Czas martwy | pomiar oscyloskopem (odstęp impulsów przy dużej częstości) albo metodą dwóch źródeł; zapis `CAL_DEAD_TIME_US` |
| Moc dawki | `DOSE_RATE` = CPM_kor × `CAL_CPM_TO_USVH` (wartość tymczasowa do czasu kalibracji) |
| Dawka skumulowana | całkowanie w SRAM MCP79410 (podtrzymanie bateryjne), utrwalanie we flashu co ustalony okres; `RESET_DOSE` |
| Alarmy | `DOSE_ALARM` z histerezą `ALARM_HYST`, progi `ALARM_*` |
| DOI-80 | powtórzenie plateau po zmianie R12 na 5,1 MΩ i `TUBE_TYPE` = 1 (jeśli tuba dostępna) |

Kryterium: parametry zapisane z `CAL_LOCK` = 1; kalibracja dozymetryczna
pozostaje poza planem.

## E6 — Hosty

- **CanSensorHub**: moduł urządzenia (komendy `RESET_DOSE`, `READ_RAW_COUNTS`,
  `GET_HV_STATUS`, zdarzenia `DOSE_ALARM`, `HV_FAULT`, parametry);
  warstwa uniwersalna z `mpcan`.
- **Narzędzie charakterystyki plateau**: przemiatanie HV z zapisem CSV
  i wykresem; wykorzystuje `READ_RAW_COUNTS`.
- **CanSensorLoggerPi**: dedykowany widok (moc dawki, CPM, dawka, HV);
  zapis działa bez zmian od E3 dzięki rejestrom wspólnym.

## E7 — Odbiór

1. Praca ciągła 24 h na wspólnej magistrali: liczniki błędów, restartów
   i `HV_FAULT` po dobie; stabilność HV i CPM tła.
2. `canconf` `full` na obrazie końcowym — 0 FAIL.
3. Wersja `app-v1.0` (`fw_version_major` = 1) w `releases/`.
4. Ewidencja: wpis egzemplarza w `node_addresses.yaml` (sekcja
   `assignments`: adres, UID, wersja), status typu w `device_types.yaml`
   z `planned` na aktywny — zgłoszenie do skrzynki
   `../CanBusCommon/.local/zgloszenia/`; dopisanie wykonuje sesja
   CanBusCommon.
5. Aktualizacja README i PLAN.md.
