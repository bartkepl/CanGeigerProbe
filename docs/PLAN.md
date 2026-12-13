# Plan realizacji oprogramowania

**Stan na: 2026-11-15** · Dotyczy: firmware aplikacji i bootloadera sondy,
integracja z magistralą CanBusCommon (profil 2).

Dokument określa zakres, założenia i kolejność prac nad oprogramowaniem
sondy. Decyzje projektowe podjęte w trakcie realizacji zapisywane są jako
ADR w [`docs/adr/`](adr/README.md).

## 1. Zakres

Sonda jest węzłem magistrali zgodnym z profilem 2 standardu
[CanBusCommon](https://github.com/bartkepl/CanBusCommon), budowanym od początku
na warstwie wspólnej:

- podmoduł `common/`, opis urządzenia `protocol/device.yaml`, kod protokołu
  generowany (`common/protocol/generate.py`), zgodność sprawdzana walidatorem
  ekosystemu;
- wspólny bootloader CAN w wersji wire 1.1 — od rewizji 2.1 standardu
  wyłącznie CAN, dołączany bez zmian
  ([CanBusCommon ADR 0006](https://github.com/bartkepl/CanBusCommon/blob/main/docs/adr/0006-bootloader-wylacznie-can.md);
  ADR 0001 sondy zastąpiony);
- aplikacja oparta na sprawdzonym zestawie modułów firmware węzła MPCC
  (scheduler kooperacyjny, warstwa CAN z oczekiwaniem na miejsce w kolejce,
  NVM we flashu, warstwa bezpieczeństwa i autotestu, IWDG, sterownik
  MCP79410, tor ADC z filtrem IQM i przeliczeniem ratiometrycznym względem
  VREFINT);
- odbiór warstwy wspólnej testerem zgodności `canconf` 1.1.0.

Numery z rejestrów wspólnych są już przydzielone i nie wymagają rewizji:

| Element | Wartość |
|---|---|
| `DEVICE_TYPE` | `0x0004` (CanGeigerProbe) |
| Zakres adresów | `0x30`–`0x3F`, domyślny `0x30` |
| Adres bootloadera | `0x30` |
| Czujniki | `GM_TUBE` (`0x30`), `HV_MONITOR` (`0x31`), `SUPPLY_MON` (`0x11`) |
| Wielkości | `DOSE_RATE` `0x40`, `CPM` `0x41`, `DOSE_ACC` `0x42`, `TUBE_HV` `0x43`, `SUPPLY_VOLTAGE` `0x12`, `SUPPLY_CURRENT` `0x13` |
| Zdolność własna | `RADIOMETRY` (bit 18) |

CanBusCommon rozróżnia rdzeń standardu od rejestrów. Rdzeń — układ
identyfikatora, warstwa uniwersalna komend, zdarzeń i parametrów, kontrakt
bootloadera — jest zamrożony i nie jest zmieniany na potrzeby węzła. Rejestry
są rozszerzalne przez dopisanie: nowy węzeł dopisuje brakujące wielkości
i typy czujników przed implementacją (`common/docs/integracja.md` §1), a numer
raz nadany nie zmienia znaczenia. Wszystko, co specyficzne dla sondy, opisuje
`device.yaml` w zakresach device-specific.

Podstawą jest **rewizja 2.1** standardu (profil 2, `meta.revision: "2.1"`,
podmoduł od commitu `6f5bf52`): bootloader wyłącznie CAN (CanBusCommon
ADR 0006), wspólna oś czasu (CanBusCommon ADR 0007) i obowiązkowa
automatyczna retransmisja CAN (CanBusCommon ADR 0008). Odbiór — tester
`canconf` 1.1.0. Węzeł nie wymaga żadnej zmiany rdzenia; wszystkie
rozstrzygnięcia tego planu mieszczą się w rdzeniu rewizji 2.1 i w opisie
urządzenia.

## 2. Założenia

| Założenie | Konsekwencja |
|---|---|
| Sonda pracuje na **wspólnej magistrali** z innymi węzłami (MPSWP, MPCC) | Węzeł nasłuchuje stale; transceiver pozostaje w trybie normalnym. Tryb Stop 2 i Standby transceivera nie są stosowane: ruch innych węzłów budziłby sondę na bieżąco, a węzeł uśpiony gubiłby zapytania hostów (bxCAN nie pracuje w Stop 2, pierwsza ramka po wybudzeniu przepada). |
| Pobór prądu ma być **możliwie najniższy** w trybie stałego nasłuchu | Strategia z sekcji 5; pobór mierzony własnym torem INA186. |
| Magistrala 500 kbit/s | Jak pozostałe węzły. Zmiana prędkości jest sprawą przyszłej wersji standardu. |
| Tuba bazowa **STS-5**, alternatywnie DOI-80 | Nastawa HV ok. 400 V; R12 = 4,7 MΩ (STS-5) lub 5,1 MΩ (DOI-80). |
| Kalibracja dozymetryczna odłożona | Do czasu kalibracji publikowane są surowe zliczenia; `DOSE_RATE` liczona ze współczynnikiem tymczasowym. |
| Transformator flybacka niedostępny w chwili uruchamiania | Generator HV realizowany jest po uruchomieniu komunikacji i toru zliczania (etap E4). |
| Jeden egzemplarz | Bez ewidencji egzemplarzy poza wpisem przy odbiorze. |

## 3. Mapa sprzętowa MCU

Przypisanie pinów odczytane z płytki (`pcb/geiger_probe.kicad_pcb`, układ U1).
Plan v5 i README podają dla `CAN_STBY` pin PA7 — stan nieaktualny.

| Pin | Sygnał | Funkcja |
|---|---|---|
| PA1 | `COMP_GM_IN` | COMP1 INP — impulsy z detektora G-M |
| PA2 | `FBACK_CTRL` | TIM2_CH3 — bramka klucza flybacka; TIM2_OC3 jest zarazem źródłem blankingu COMP1 |
| PA5 | `HV_meas` | ADC1 IN10 — dzielnik HV /1001 |
| PA6 | `VIN_SENSE` | ADC1 IN11 — dzielnik Vin 11:1 |
| PA7 | `I_SENS` | ADC1 IN12 — wyjście INA186 (G = 200, shunt 0,5 Ω) |
| PB0 | `EN_I_SENS` | wyjście — włączenie INA186 |
| PA9 | `CAN_STBY` | wyjście — ATA6561 STBY, stan niski = tryb normalny |
| PA10 | `CAN_R_CTRL` | wyjście — terminacja split (PhotoMOS), stan wysoki = załączona |
| PA11 / PA12 | `CAN_RX` / `CAN_TX` | bxCAN |
| PA15 | `CAN_RX_IT` | wejście połączone z `CAN_RX` przez 10 Ω (rezerwa na wybudzanie) |
| PB6 / PB7 | I2C1 SCL / SDA | MCP79410 |
| PC14 | `CLK` | wyjście MFP MCP79410 (32,768 kHz) — LSE w trybie bypass |
| PA13 / PA14 / PB3 | SWD + SWO | Tag-Connect |
| PA0, PA3, PA4, PA8, PB1, PB4, PB5, PC15 | — | niepodłączone |

Płytka nie ma wolnego USART: PA2/PA3 zajmuje flyback, PA9/PA10 sterowanie
transceiverem, PB6/PB7 magistrala I2C.

## 4. Opis urządzenia — zarys `device.yaml`

Zarys do uszczegółowienia w etapie E0; numery parametrów i komend
własnych nadaje `device.yaml`, numery wielkości i czujników — wyłącznie
rejestry wspólne.

**Kanały telemetrii:** `CPM`, `DOSE_RATE`, `DOSE_ACC`, `TUBE_HV`, `MCU_TEMP`,
`VDDA`, `SUPPLY_VOLTAGE` (VIN_SENSE), `SUPPLY_CURRENT` (INA186).

**Czujniki:** `GM_TUBE`, `HV_MONITOR`, `SUPPLY_MON`, `MCU`.

**Parametry własne:**

| Grupa | Parametry |
|---|---|
| Tuba i HV | typ tuby, nastawa HV, dolny i górny limit HV, włączenie HV |
| Detekcja | próg komparatora (DAC1) |
| Pomiar | tryb uśredniania (stałe okno / adaptacyjne), długość okna |
| Alarmy | progi mocy dawki, próg dawki, histereza |
| Kalibracja (`CAL_LOCK`) | współczynnik CPM → µSv/h, czas martwy tuby, wzmocnienie i offset toru HV, toru VIN i toru prądu, czas przewodzenia klucza flybacka (w granicach wkompilowanych) |

**Komendy własne:** `RESET_DOSE` (z bajtem zabezpieczającym),
`READ_RAW_COUNTS` (surowa liczba zliczeń i czas pomiaru z podstawy LSE —
dla metrologii po stronie hosta), `GET_HV_STATUS` (liczba impulsów
flybacka, wypełnienie, przyczyna ostatniego błędu).

**Zdarzenia własne:** `DOSE_ALARM` (poziom, kierunek przejścia),
`HV_FAULT` (przyczyna).

**Dawka skumulowana** przechowywana jest w podtrzymywanej bateryjnie pamięci
SRAM układu MCP79410 i okresowo utrwalana we flashu — zapis przeżywa zanik
zasilania bez zużywania flasha przy każdej aktualizacji.

**Wymagania warstwy wspólnej** (`common/docs/integracja.md` §6), każde
odpowiadające usterce wykrytej przy migracji wcześniejszych węzłów: ramka
identyfikacyjna 28 B z jawnie wyzerowanym buforem; bajty zabezpieczające
`RESET`, `ENTER_BOOTLOADER`, `LOAD_DEFAULTS`; egzekwowanie `CAL_LOCK`;
nadawanie segmentów z oczekiwaniem na miejsce w kolejce; `TransmitFifoPriority`
włączone w `.ioc` i w kodzie; automatyczna retransmisja sprzętowa
(`AutoRetransmission = ENABLE`, `NART` = 0) w aplikacji i w bootloaderze —
CanBusCommon ADR 0008, w obu `.ioc` sondy ustawiona od początku, a wspólne
źródła bootloadera wymuszają ją niezależnie od `.ioc`; licznik sekwencji telemetrii indeksowany pozycją
kanału; brak odpowiedzi na rozgłoszeniowe `SET_TIME_SYNC`; bitmapa
`CAPABILITIES` zgodna z implementacją.

**Zdolności** (`CAPABILITIES`, zgodne z implementacją — CanBusCommon
ADR 0001): `TELEMETRY`, `SENSORS`, `PARAMS_NV`, `RTC`, `BOOTLOADER`,
`TIME_SYNC`, `LIST_PARAMS`, `LIST_CHANNELS`, `COUNTERS`, `SELF_TEST`,
`CAL_LOCK`, `ADDR_CONFLICT_DETECT`, `STATUS_EXT`, `RADIOMETRY`.
Niedeklarowane: `TIME_SOURCE` i `TIME_SYNC_PRECISE` (niżej) oraz
`RANGE_LIMITS` — alarmy radiometryczne są zdarzeniami własnymi.
Bit deklarowany jest dopiero wtedy, gdy obsługa jest w obrazie — etapami
E2/E3, nie na zapas.

**Wspólna oś czasu (rewizja 2.1,** `common/docs/czas.md`**).** Dopasowanie
do sondy:

| Zagadnienie | Rozstrzygnięcie |
|---|---|
| Rola | **odbiorca poziomu 1** (`TIME_SYNC`). Sonda nie jest wzorcem czasu: MCP79410 bez dyscypliny zewnętrznej nie jest wzorcem (`czas.md`, wzorzec p. 4), więc `TIME_SOURCE`, `TIME_SYNC_PERIOD` i `TIME_HOLDOVER` nie występują |
| Przyjęcie | ramka od 4 B, `QUALITY` = 0 dla ramki 6 B; reguła wyboru źródła (jakość nie gorsza od bieżącej albo milczenie bieżącego źródła dłużej niż dwa jego okresy — okres mierzony z odstępu kolejnych ramek tego źródła); brak odpowiedzi |
| Zegar | `UNIX` + `MS` odniesione do licznika milisekund (SysTick z MSI dostrojonego do LSE); zapis rejestru sekund MCP79410 odłożony do najbliższej pełnej sekundy wyliczonej z `MS` |
| Status | `TIME_SOURCE` = `ARG` ostatniej przyjętej ramki, `0xFF` od startu do pierwszej synchronizacji; `TIME_AGE_S` nasycane na `0xFFFF`; oba wypełniane jawnie w 13-bajtowej odpowiedzi `GET_STATUS_EXT`; `ERR2.TIME_UNSYNCED` spójne z `TIME_SOURCE = 0xFF` (kontrola `CMD-016`) |
| `HEARTBEAT` | bit `FLAGS.TIME_SYNCED`, dopóki od przyjęcia minęło mniej niż `valid_s` (3600 s) |
| `GET_TIME` / `SET_TIME` | układ `time_layout` — pola **binarne**, przeliczenie na BCD w sterowniku MCP79410 |
| Poziom 2 | **nie deklarowany** — jest provisional, a sonda nie potrzebuje dokładności poniżej milisekundy (zliczenia agregowane w oknach sekundowych). TTCM w CAN1 pozostaje wyłączony; włączenie poziomu 2 w przyszłości wymaga tylko kodu (TTCM ustawiany w trybie inicjalizacji) i trzeciego filtra (niżej) |

**Filtry CAN.** Sonda przyjmuje sprzętowo wyłącznie ramki z polem `NODE`
(bity 23:16) równym własnemu adresowi albo `0xFF`: dwa filtry 32-bitowe
z maską `0x00FF0000`. Obejmuje to zapytania do węzła, rozgłoszenia
(`SET_TIME_SYNC`, wykrywanie) oraz ramki innego węzła nadającego z tym samym
adresem (wykrywanie konfliktu). Ruch pozostałych węzłów nie budzi rdzenia
(sekcja 5). Filtry ustawia kod (`wsc_can`), nie CubeMX; po zmianie adresu
filtr jest przeładowywany. Poziom 2 wymagałby trzeciego filtra na zdarzenia
`TIME_SYNC`/`TIME_FOLLOW_UP` (`NODE` = adres wzorca).

## 5. Strategia poboru prądu

Węzeł pracuje w trybie Run/Sleep ze stałym nasłuchem magistrali. Pobór
ogranicza się środkami, które nie naruszają dostępności węzła:

| Odbiornik | Środek |
|---|---|
| Rdzeń | MSI 4 MHz z autotrimem do LSE, zakres napięcia Range 2, `WFI` między zdarzeniami |
| Przerwania CAN | filtry sprzętowe na własny adres i `0xFF` (sekcja 4) — ramki innych węzłów nie budzą rdzenia, w odróżnieniu od MPCC (filtr „przyjmij wszystko”) |
| ADC | pojedyncze skany wyzwalane programowo co okres pomiaru, ADC wyłączany między skanami; zegar ADC z SYSCLK (bez PLLSAI1) |
| INA186 | włączany na czas pomiaru (`EN_I_SENS` + ustalenie filtra RC τ = 100 µs, ok. 0,5 ms) |
| Wyjście MFP | podciągnięcie R18 10 kΩ pobiera ok. 165 µA (wyjście open-drain, wypełnienie 50 %); przewidziana zmiana na 47–100 kΩ po sprawdzeniu zboczy na PC14 i stabilności LSE |
| Flyback | serie impulsów wyłącznie na żądanie pętli regulacji HV |
| DAC1 | kanał wewnętrzny bez bufora; tryb sample-and-hold jako późniejsza optymalizacja |
| Piny wolne | stan analogowy |
| Pomiar VBAT | nieużywany (mostek pomiarowy wyłączony) |

Decyzję zapisuje [ADR 0002](adr/0002-strategia-poboru-pradu.md).
Największym odbiornikiem pozostaje transceiver w trybie normalnym. Budżet
weryfikowany jest pomiarem własnym węzła w etapie E1 i po każdym etapie
zmieniającym pracę peryferiów.

## 6. Bezpieczeństwo generatora HV

Pętla bang-bang reguluje HV na podstawie odczytu dzielnika. Przerwa w gałęzi
R9/R10 daje odczyt bliski zera, na który pętla odpowiada ciągłym
dostarczaniem energii — napięcie rośnie bez ograniczenia. Wymagania:

- **twardy limit HV wkompilowany w obraz**, niezależny od parametrów;
- **budżet impulsów** na jednostkę czasu, przekroczenie wyłącza generator;
- **kontrola wiarygodności**: każda seria impulsów musi podnieść odczyt HV
  o wartość oczekiwaną z energii serii; brak przyrostu po N seriach wyłącza
  generator i zgłasza `HV_FAULT`;
- **łagodny start** po włączeniu HV;
- HV wyłączone w bootloaderze (PA2 w stanie resetu, R7 trzyma bramkę nisko),
  przy `ENTER_BOOTLOADER`, przy `HV_FAULT` i po każdym resecie do czasu
  odczytu konfiguracji;
- czas przewodzenia klucza w granicach wkompilowanych (nasycenie rdzenia,
  prąd szczytowy klucza).

Mechanizmy zapisuje [ADR 0003](adr/0003-bezpieczenstwo-generatora-hv.md); wartości liczbowe uzupełnia E4.

## 7. Etapy

| Etap | Zakres | Wymaga | Kryterium zakończenia |
|---|---|---|---|
| **E0** Specyfikacja | podmoduł `common/`; `device.yaml`; konfiguracje CubeMX aplikacji i bootloadera (sekcja 8); ADR 0002 (pobór prądu), ADR 0003 (bezpieczeństwo HV) | — | walidator ekosystemu bez błędów, `generate.py --check` aktualne, oba projekty budują się — **zakończony 2026-11-15** |
| **E1** Uruchomienie sprzętu | szyny zasilania i pobór, SWD, LSE z MFP i autotrim MSI, MCP79410, tory ADC (VIN, I_SENS, VREFINT, temperatura), CAN i terminacja, bootloader i skok do aplikacji, próby wartości R18 | zmontowana płytka | ramki na magistrali, aplikacja wgrana przez bootloader CAN |
| **E2** Warstwa wspólna | moduły firmware z MPCC: protokół, NVM, bezpieczeństwo i autotest, IWDG, liczniki, wykrywanie konfliktu adresu; odbiorca wspólnej osi czasu poziomu 1 (sekcja 4) z `GET_STATUS_EXT` 13 B; filtry CAN | jw. | `canconf` 1.1.0 poziom `full` (w tym grupa `SYN`, `CMD-016`, `DIS-007`): 0 FAIL; obraz `app-v0.1` w `releases/` |
| **E3** Tor zliczania | COMP1 → LPTIM1, próg z DAC1, licznik 32-bitowy, CPM, `READ_RAW_COUNTS`; badanie generatorem impulsów podanym na `COMP_GM` | generator impulsów | zgodność z zadaną częstotliwością do ok. 10 kCPS; telemetria rejestrowana przez CanSensorLoggerPi bez zmian w rejestratorze |
| **E4** Generator HV | seria w pętli otwartej, pętla zamknięta, łagodny start, limity, `HV_FAULT`; badanie przerwanego dzielnika; badanie blankingu (HV włączone, tuba odłączona — zero zliczeń); tętnienie HV; pobór w funkcji częstości zliczeń | transformator T1 | HV STS-5 stabilne w ±1 %, wszystkie badania bezpieczeństwa zaliczone |
| **E5** Tuba i dozymetria | charakterystyka plateau STS-5, wybór nastawy HV i progu, czas martwy, korekcja czasu martwego, uśrednianie adaptacyjne, `DOSE_RATE`, `DOSE_ACC`, alarmy; współczynnik tymczasowy | tuba | parametry zapisane z `CAL_LOCK` |
| **E6** Hosty | moduł urządzenia w CanSensorHub, narzędzie charakterystyki plateau, dedykowany widok w CanSensorLoggerPi | — | — |
| **E7** Odbiór | praca ciągła 24 h, liczniki po dobie, wersja 1.0, wpis egzemplarza w `node_addresses.yaml` | — | — |

Procedurę E1 opisuje [E1_URUCHOMIENIE.md](E1_URUCHOMIENIE.md), zakres prac E2–E7 —
[ETAPY.md](ETAPY.md).

Etap E3 nie zależy od transformatora: tor zliczania badany jest sygnałem
z generatora. Kalibracja dozymetryczna (współczynnik µSv/h względem źródła
lub przyrządu wzorcowego) pozostaje poza zakresem planu do czasu ustalenia
metody.

Każdy obraz wgrany na sprzęt trafia przed wgraniem do `releases/` wraz
z `MANIFEST.txt`, wg zasad wspólnych dla rodziny węzłów.

## 8. Konfiguracja CubeMX

Wartości bazowe odpowiadają sprawdzonej konfiguracji MPCC; odstępstwa
opisane są w kolumnie uwag.

### 8.1 Aplikacja — `firmware/CanGeigerProbe/CanGeigerProbe.ioc`

| Blok | Ustawienie | Uwagi |
|---|---|---|
| RCC | MSI 4 MHz (Range 6) jako SYSCLK; AHB, APB1, APB2 /1 | |
| RCC | Power Regulator Voltage Scale: Range 2 | |
| RCC | LSE nie włączany w CubeMX | bypass z MFP włącza kod, z powrotem do samego MSI przy braku sygnału (wzorzec MPCC) |
| RCC | HSI, PLL, PLLSAI1 wyłączone; zegar ADC: SYSCLK; zegar LPTIM1: PCLK | odstępstwo od MPCC (PLLSAI1) — pobór prądu |
| RTC, IWDG | nie konfigurowane w CubeMX | IWDG konfigurowany w kodzie; czas z MCP79410 |
| CAN1 | Prescaler 1, BS1 6 TQ, BS2 1 TQ, SJW 1 → 500 kbit/s, punkt próbkowania 87,5 % | |
| CAN1 | Transmit FIFO Priority: ENABLE | wymaganie warstwy wspólnej |
| CAN1 | Time Triggered Communication Mode, Automatic Bus-Off Management, Automatic Wake-Up Mode, Receive FIFO Locked Mode: DISABLE; Automatic Retransmission: ENABLE (No-Automatic Retransmission = DISABLE) | odzysk po bus-off robi `wsc_can`; TTCM tylko dla poziomu 2 czasu; retransmisja obowiązkowa (CanBusCommon ADR 0008) — tu odstępstwo od MPCC, który miał `DISABLE` |
| CAN1 | NVIC: CAN1_RX0, CAN1_TX | |
| GPIO | PA9 `CAN_STBY` output, stan początkowy Low | |
| GPIO | PA10 `CAN_R_CTRL` output, Low | terminację ustawia kod wg parametru |
| GPIO | PB0 `EN_I_SENS` output, Low | |
| GPIO | PA15 `CAN_RX_IT` input, bez podciągania, bez EXTI | |
| GPIO | PA2: pull-down | |
| Code Generator | „Set all free pins as analog” | |
| ADC1 | IN10, IN11, IN12, VREFINT, TEMPSENSOR; bez VBAT | |
| ADC1 | scan, Continuous: DISABLE, wyzwalanie programowe, DMA Normal | odstępstwo od MPCC (ciągły, Circular) — pobór prądu |
| ADC1 | oversampling 16×, przesunięcie 2 bity | wzorzec MPCC (pełna skala 16380) |
| ADC1 | czas próbkowania: IN11, VREFINT, TEMP — 640,5; IN10, IN12 — 247,5 | |
| DMA | ADC1 → DMA1 Ch1, halfword; NVIC DMA1_Ch1 | |
| COMP1 | INP = PA1; INM = DAC1 kanał 1 | kanał 2 ma wyjście na PA5 (pomiar HV) |
| COMP1 | Ultra Low Power, histereza Medium, bez okna, bez EXTI | |
| COMP1 | Blanking: TIM2_OC3 | |
| COMP1 | Output Polarity: **Inverted** | impuls obniża sygnał poniżej progu; przy polaryzacji odwrotnej spoczynek = stan niski, a blanking (wymusza stan niski) nie tworzy zboczy liczonych przez LPTIM1 |
| COMP1 | bez wyjścia na pin | COMP1_OUT jest alternatywą PB0 (`EN_I_SENS`) |
| DAC1 | wyłącznie kanał 1, „connected to on-chip peripherals”, bufor wyłączony | kanał 2 usunięty |
| LPTIM1 | w CubeMX: „Counts internal clock events”, Prescaler Div1, Trigger Software | CubeMX w tym trybie nie udostępnia wyboru wejścia, a tryb „external” zajmuje pin LPTIM1_IN1 (PB5). Counter source External, Input1 = COMP1, filtr 8 taktów i ARR 0xFFFF ustawia kod w `USER CODE LPTIM1_Init 2` |
| LPTIM1 | NVIC: LPTIM1 global | rozszerzenie licznika do 32 bitów |
| TIM2 | CH3 PWM Generation, prescaler 0, preload ARR i CCR, polaryzacja High | okres i szerokość impulsu ustawia kod; Pulse = 0 |
| TIM2 | DMA: TIM2_UP → DMA1 Ch2, Memory → Peripheral, Normal, word; NVIC DMA1_Ch2 | seria N impulsów sprzętowo, bez przerwań |
| I2C1 | Standard 100 kHz; DMA RX → Ch7, TX → Ch6; NVIC I2C1 EV/ER, DMA1 Ch6/Ch7 | wzorzec MPCC |
| NVIC | PriorityGroup 4, SysTick priorytet 15 | wzorzec MPCC |
| SYS | Debug: Serial Wire (SWO dopuszczalne) | |
| Project | STM32CubeIDE, pakiet FW_L4 jak w MPCC, kod inicjalizacji w `main.c` | |

Po wygenerowaniu, poza CubeMX: skrypt linkera — `FLASH ORIGIN = 0x08004000,
LENGTH = 0x3B800` i sekcja `.noinit (NOLOAD)`; `SCB->VTOR = 0x08004000`
w `USER CODE 1` funkcji `main()`.

### 8.2 Bootloader — `firmware/CanGeigerProbe_BL/CanGeigerProbe_BL.ioc`

Nowy projekt CubeMX, nie kopia `MPCC_BL`: konfiguracja MPCC zawiera USART1
na PB6/PB7 (tu I2C) i piny nieobecne na tej płytce.

| Blok | Ustawienie |
|---|---|
| RCC | MSI 4 MHz jako SYSCLK |
| CAN1 | 500 kbit/s: Prescaler 1, **BS1 5, BS2 2, SJW 2** (punkt próbkowania 75 %, tolerancja zegara ok. 1 %); NVIC CAN1_RX0, CAN1_TX. Zmiana 2026-12-13 w E1: przy BS1 6 / BS2 1 / SJW 1 (tolerancja ok. 0,48 %) bootloader na niekorygowanym MSI 4 MHz nie odbierał ramek `PROG_DATA` (8 B) — Hub: `BL_ST_SEQ (brak ramki #0)` we wszystkich próbach, ramki krótkie przechodziły. Po zmianie aplikacja wgrana przez CAN za pierwszym razem |
| GPIO | PA9 output Low, etykieta **`CAN_S`** (nazwa oczekiwana przez kod wspólny; stan niski = tryb normalny także w ATA6561) |
| GPIO | PA10 output, etykieta **`CAN_R_CTRL`** |
| Pozostałe | bez USART, ADC, TIM2; PA2 w stanie resetu |

Po wygenerowaniu, poza CubeMX: folder połączony `Core/Common` →
`common/bootloader`; `bl_board.h` z szablonu (`BL_NODE_ID 0x30`,
`BL_DEVICE_TYPE 0x0004`, `BL_VER_MINOR 1`); skrypt linkera `FLASH LENGTH = 16K`;
wywołanie `bl_core_run(&hcan1)` w `USER CODE 2`. Od rewizji 2.1 standardu
bootloader jest wyłącznie CAN, więc projekt nie potrzebuje zaślepki UART ani
symbolu `HAL_UART_MODULE_ENABLED` (ADR 0001 sondy zastąpiony przez
CanBusCommon ADR 0006).

## 9. Zagadnienia otwarte

- **Zgłoszenia do warstwy wspólnej** — błędy, niejasności i propozycje
  (w tym dopisania do rejestrów) trafiają do lokalnej skrzynki
  `../CanBusCommon/.local/zgloszenia/` (format: `.local/README.md`
  w CanBusCommon), nie do plików śledzonych przez git w CanBusCommon.
  Rozstrzyga sesja CanBusCommon.

- ~~**Polaryzacja wyjścia COMP1**~~ — rozwiązane 2026-11-15: `.ioc` i `main.c`
  z `COMP_OUTPUTPOL_INVERTED` (spoczynek niski, blanking bez zboczy).
  Potwierdzenie na sprzęcie: E1 krok 9.

- **Taktowanie bitu CAN aplikacji** — bootloader przeszedł na BS1 5 / BS2 2 /
  SJW 2 (§8, E1). Aplikacja ma BS1 6 / BS2 1 / SJW 1 i opiera dokładność
  na autotrimie MSI z LSE (MCP79410); przy braku LSE pracuje na samym MSI
  z tym samym zbyt małym marginesem. Do decyzji w E2: te same ustawienia
  co w bootloaderze. Problem dotyczy wszystkich bootloaderów rodziny —
  zgłoszony do skrzynki CanBusCommon.

- **Poziom 2 wspólnej osi czasu** — do rozważenia po jego zatwierdzeniu
  pomiarem w standardzie; dla sondy bez potrzeby funkcjonalnej.

- **Skuteczność blankingu TIM2_OC3** — obejmuje wyłącznie czas przewodzenia
  klucza; zakłócenia przy wyłączeniu klucza wymagają sprawdzenia w E4.

## 10. Baza wspólna z CanGnssNode

Sonda i CanGnssNode (ten sam MCU STM32L432KC, ten sam MCP79410 jako źródło
LSE) mają wspólną bazę firmware. Plan bazy prowadzi ten dokument;
CanGnssNode się do niego odwołuje.

- Źródło modułów: MPCC, commit `351806e` — `wsc_sched`, `wsc_can`
  (`send_wait`, `TX_DROPPED`), `wsc_config`, `wsc_nvm_flash`, `wsc_safety`,
  `wsc_selftest`, `wsc_watchdog`, `wsc_status`, `wsc_i2c`, `wsc_mcp79410`,
  `wsc_clock`, tor ADC z filtrem IQM.
- Pliki `wsc_*` bazy są **identyczne** w obu repozytoriach. Różnice między
  węzłami przechodzą przez parametry wywołań (uchwyty HAL, adres, maski,
  liczby kanałów) i przez pliki węzła (`node_*`), nie przez `#ifdef`.
- Filtry sprzętowe CAN (`NODE` ∈ {własny, 0xFF}, przeładowanie po zmianie
  `NODE_ID`) i `TX_FRAMES` liczone przy `TXOK = 1` należą do bazy
  (`wsc_can_init(hcan, node)`, `wsc_can_set_node(node)`).
- Zmiana pliku bazy w jednym repozytorium jest przenoszona do drugiego
  w tym samym kroku prac; pochodzenie każdego pliku zapisane jest w jego
  nagłówku.

Zmiany bazy względem MPCC `351806e` (do przeniesienia do CanGnssNode przy
jego E2; pliki z CanGeigerProbe kopiowane bez zmian):

| Plik | Zmiana | Commit |
|---|---|---|
| `wsc_can` | filtry sprzętowe `NODE` ∈ {własny, 0xFF}, `wsc_can_init(hcan, node)`, `wsc_can_set_node()`; `TX_FRAMES` przy `TXOK`; odświeżanie IWDG w `send_wait` przywrócone (w obrazie E1 CanGnssNode usunięte) | `8ba3a1e`, `84fd1cf` |
| `wsc_i2c` | piny SCL/SDA odzysku magistrali w `wsc_i2c_init(hi2c, &pins)` (MPCC: na stałe PA9/PA10); `wsc_i2c_report(ok)` — transakcje blokujące HAL (`wsc_mcp79410`) liczone do błędów, 2 kolejne błędy → odzysk; `wsc_i2c_clear_counters()` | `93b1405` |
| `wsc_status` | bez zależności od `wsc_sensors`/`wsc_adc` MPCC: stan czujników, ADC, I2C i VBAT podaje węzeł setterami (`wsc_status_set_sensors()` itd.); okno startowe w `wsc_status_init(grace_ms)` | `93b1405` |
| `wsc_config` | zakresy typów bez znaku (u8/u16/u32) porównywane bez znaku — granica u32 > INT32_MAX (np. `ALARM_DOSE` 4 000 000 000, `CAL_DATE`) trafia do pola `int32_t` jako liczba ujemna i odrzucała każdy zapis; zgłoszone do CanBusCommon | `ecfa92e` |
| `wsc_sched`, `wsc_safety`, `wsc_selftest`, `wsc_watchdog`, `wsc_nvm_flash`, `wsc_clock`, `wsc_mcp79410` | bez zmian | — |

Rekord `.noinit` (`wsc_safety`) leży nad pamięcią RAM bootloadera
(BL do `0x20000694`, rekord od `0x20000974` w build 5), więc przeżywa
przejście BL → aplikacja.
