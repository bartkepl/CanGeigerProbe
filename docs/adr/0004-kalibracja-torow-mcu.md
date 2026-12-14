# ADR 0004 — Kalibracja torów pomiarowych MCU

**Stan:** przyjęta; punkty 4–5 (protokół) zastąpione 2026-12-14 przez ADR 0010 CanBusCommon
**Data:** 2026-12-13
**Dotyczy:** `node_adc` (korekcja), parametry `CAL_VIN_*`, `CAL_ISENS_*`,
`CAL_HV_*`, `CAL_DATE`, komenda urządzenia `CAL_POINT`, procedura
kalibracji z multimetrem HP 34401A, sonda HV

> **Zmiana 2026-12-14 (build 7).** Propozycja tej decyzji weszła do rdzenia
> standardu w rewizji 2.2 (CanBusCommon ADR 0010): komenda `CAL_POINT` ma
> teraz kod uniwersalny 0x23 (zdolność `CAL_POINT`), `CAL_DATE` jest
> parametrem uniwersalnym 0x0D, tory opisuje sekcja `calibration_channels`
> w `device.yaml`, a obliczenia robi wspólny moduł `wsc_cal`. Odpowiedź
> ma 6 B (`X` + `SPREAD`, rozrzut 8 pomiarów okna); para A/B wygasa po
> 600 s i po restarcie; okno niepełne lub nasycone daje `ERR_NOT_READY`.
> Kody 0x83 i 0x38 poniżej są historyczne. Model, metrologia, kryteria
> i sonda HV obowiązują bez zmian.

## Kontekst

MCU mierzy trzy wielkości przez elementy o tolerancjach, których kalibracja
fabryczna ST nie obejmuje:

| Kanał | Układ | Główne źródła błędu |
|---|---|---|
| `SUPPLY_VOLTAGE` | V_zas → dzielnik R25 1 MΩ / R26 100 kΩ → IN11 | tolerancja dzielnika (do ok. ±2 % wzmocnienia), VREFINT_CAL, impedancja źródła 91 kΩ |
| `SUPPLY_CURRENT` | bocznik R27 0,5 Ω → INA186A4 (G = 200) → IN12 | **offset wzmacniacza × 200** (rząd 100 µA przy poborze kilku mA), tolerancja bocznika i wzmocnienia; wyjście INA nie schodzi do 0 V |
| `TUBE_HV` | dzielnik 2 × 500 MΩ / 1 MΩ → IN10 | tolerancja i współczynnik napięciowy rezystorów HV, upływność |

Tor zasilania (netlista `pcb/`): złącze → FB1 → D6 → D7 → **V_zas** →
(dzielnik VIN_SENSE, zasilanie INA186) → R27 → wejście LT8606. Pomiar
napięcia leży więc za diodą D7 i przed bocznikiem.

`VDDA` i `MCU_TEMP` korzystają z kalibracji fabrycznej (VREFINT_CAL,
TS_CAL1/2) i nie mają współczynników użytkownika.

Operator dysponuje multimetrem HP 34401A, zasilaczem laboratoryjnym, nie ma
źródła wysokiego napięcia.

## Rozważane warianty

| Wariant | Ocena |
|---|---|
| A. Współczynniki liczone na hoście i wpisywane `WRITE_PARAM` | odrzucony — operator musi znać wartości nominalne węzła, a host liczyć; łatwo o pomyłkę |
| B. Węzeł zbiera pary (odczyt własny, odczyt miernika) i sam liczy c0, c1 | **przyjęty** — operator wpisuje tylko wskazanie miernika |
| C. Kompensacja spadku na D7 prądem | odrzucona — to model, nie kalibracja; pomiar ma wskazywać, czy przetwornica dostaje dość napięcia |
| D. HV ze znanego źródła zewnętrznego | odrzucony — brak źródła; źródłem jest generator sondy |

## Decyzja

### Część programowa

1. **Model liniowy** y = c1 · y_nom + c0 dla `SUPPLY_VOLTAGE`,
   `SUPPLY_CURRENT` i `TUBE_HV`. Nieliniowość ADC, INA186 i dzielników
   w zakresie pracy jest pomijalna.
2. **Korekcja w jednym miejscu** — `node_adc`, zaraz po przeliczeniu
   nominalnym. Telemetria, `READ_AVG`, `READ_SENSOR`, kryteria
   `SENSOR_FAULT` i progi HV (E4) widzą tę samą wartość (wzorzec MPSWP
   `wsc_calib`).
3. **Współczynniki w pamięci podręcznej**, wczytywane w `apply_params()`;
   zmiana działa od razu.
4. **Komenda urządzenia `CAL_POINT`** (0x83, zakres komend urządzenia;
   rdzeń CanBusCommon bez zmian):
   - ARG = kanał (`SUPPLY_VOLTAGE` 0x12, `SUPPLY_CURRENT` 0x13,
     `TUBE_HV` 0x43);
   - dane: numer punktu u8 (0 = A, 1 = B) i odczyt miernika i32
     w jednostkach wielkości (mV, µA, 0,1 V);
   - węzeł zapamiętuje parę (odczyt miernika, własna średnia nominalna
     bez korekcji z ostatnich kilku sekund) i odsyła tę średnią;
   - po punkcie B liczy c1 = (wzB − wzA) / (xB − xA),
     c0 = wzA − c1 · xA, sprawdza zakresy parametrów, wpisuje
     `CAL_*_C0/C1` i `CAL_DATE`, wysyła `CONFIG_CHANGED`;
   - tylko przy `CAL_LOCK` = 0 (inaczej `ERR_READONLY`); trwałe dopiero
     po `SAVE_CONFIG`.
5. **`CAL_DATE`** — parametr 0x38, u32, czas UNIX ostatniej kalibracji,
   kalibracyjny. Węzeł wpisuje go przy punkcie B z RTC (0, gdy RTC nie był
   ustawiony od startu).
6. **Nowe parametry przed pierwszą kalibracją.** Zapis NVM zawiera liczbę
   parametrów; zmiana tablicy unieważnia zapis i przywraca wartości
   domyślne — razem ze współczynnikami.

### Część metrologiczna

1. **`SUPPLY_VOLTAGE` to napięcie zasilania** mierzone w V_zas (za D7).
   Spadek na D7 nie jest kompensowany. Miernik wzorcowy w punkcie
   kalibracji przykłada się do V_zas (np. katoda D7 / C20), nie do złącza.
2. **Prąd**: amperomierz 34401A w szereg z zasilaniem. Prąd dzielnika
   R25/R26 (ok. 11 µA przy 12 V) płynie poza bocznikiem — trafia do c0;
   kalibracja przy napięciu roboczym. Drugi punkt: dociążenie szyny 3,3 V
   (np. rezystor z pinów VCC/GND złącza TC2030 J2), od E4 także włączony
   generator HV.
3. **HV**: źródłem jest generator sondy (E4), punkty A i B to dwie nastawy
   `HV_SETPOINT` (np. 350 i 450 V), wzorzec — sonda HV z 34401A
   ([dodatek](#dodatek--sonda-hv-do-hp-34401a)).
4. **Weryfikacja** w trzecim punkcie, niebiorącym udziału w dopasowaniu.
   Kryteria: `SUPPLY_VOLTAGE` ±0,5 % ±20 mV, `SUPPLY_CURRENT` ±2 % ±20 µA,
   `TUBE_HV` ±1 %.
5. **Warunki i ślad**: nagrzewanie ok. 10 min, temperatura otoczenia
   i `MCU_TEMP`, przyrząd (model, numer, ważność wzorcowania), punkty,
   współczynniki, wynik weryfikacji — protokół
   `docs/pomiary/kalibracja-<data>.md`.
6. **Dryft** temperaturowy sprawdzany w E7 (24 h). Człon temperaturowy
   tylko, jeśli dryft okaże się istotny.

## Konsekwencje

- Bez zmian rdzenia CanBusCommon; `device.yaml` dostaje komendę 0x83
  i parametr 0x38 (zakres urządzenia).
- CanSensorHub potrzebuje pola „odczyt miernika” przy kanałach i obsługi
  `CAL_POINT` — zgłoszenie do skrzynki Huba.
- Kalibracja VIN i prądu możliwa od E2 krok 2.5, HV od E4.

## Dodatek — sonda HV do HP 34401A

Wskazówki wykonania; części dobiera użytkownik.

**Układ.** Dzielnik 1 GΩ / 1 MΩ (1:1001, jak na płytce). 450 V daje
ok. 0,45 V — zakres 1 V miernika. Obciążenie HV ok. 0,45 µA, tyle samo co
dzielnik sondy; pętla regulacji trzyma własny dzielnik, więc dodatkowe
obciążenie nie fałszuje porównania.

**Miernik.** Zakres DCV 1 V (albo 10 V), **INPUT R = > 10 GΩ** (w 34401A:
ustawienie „Input R” na HI-Z / AUTO dla zakresów do 10 V). Przy 10 MΩ
dzielnik dolny 1 MΩ zostałby zbocznikowany o ok. 10 %. Prąd polaryzacji
wejścia (< 30 pA) daje na 1 MΩ poniżej 30 µV — pomijalne. NPLC 10 lub
więcej, funkcja średniej (MATH/STATS).

**Rezystor górny 1 GΩ:**
- napięcie pracy ≥ 1 kV (zapas względem 400–500 V),
- **mały współczynnik napięciowy** (VCR, ppm/V) — od niego zależy, czy
  stosunek zmierzony przy kilkudziesięciu woltach obowiązuje przy 450 V;
  rezystory grubowarstwowe „HV/precision” z podanym VCR, unikać zwykłych
  rezystorów wysokoomowych bez tej specyfikacji,
- tolerancja nieistotna (stosunek się wzorcuje), istotna stabilność i TCR,
- długi korpus (droga upływu); ewentualnie 2 × 500 MΩ szeregowo.

**Rezystor dolny 1 MΩ:** metalizowany, 0,1 %, TCR ≤ 25 ppm/K.

**Wykonanie mechaniczne:**
- rezystor górny w powietrzu albo na czystej płytce z frezem pod korpusem;
  po lutowaniu umyć alkoholem izopropylowym i wysuszyć — upływność 10 GΩ
  na powierzchni to już 10 % błędu;
- obudowa izolacyjna (rura z PTFE/PE, akryl), grot z osłoną, przewód
  wysokonapięciowy po stronie HV;
- dolny rezystor przy gnieździe wyjściowym, do miernika krótki przewód
  ekranowany (ekran = COM); opcjonalnie kondensator 1–10 nF równolegle do
  1 MΩ (filtr tętnień flybacka; nie zmienia stosunku DC);
- przewód masy sondy do masy HV na płytce (CATHODE/GND), nie przez miernik.

**Wzorcowanie stosunku bez źródła HV:**
1. Zasilacz laboratoryjny 30–60 V na wejście sondy (wyjście sondy do
   34401A w konfiguracji docelowej: zakres 1 V, HI-Z).
2. Zmierzyć napięcie wejściowe tym samym 34401A (zakres 100 V) i wyjście
   sondy; stosunek k = U_we / U_wy. Powtórzyć dla 2–3 napięć — zmiana k
   z napięciem pokazuje VCR i upływność.
3. Zapisać k w protokole; przy kalibracji HV wskazanie = k · U_wy.
4. Sondę przechowywać czystą i suchą; przed użyciem kontrola k przy 30 V.
