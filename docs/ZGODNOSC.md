# Zgodność z CanBusCommon — przegląd ręczny (E2 krok 2.9)

Przegląd listy `common/CONFORMANCE.md` (rewizja 2.2, CanBusCommon `5bae98f`)
dla obrazu `app-v0.0-build8`. Rewizja 2.3 (`75aa8ec`, obraz `app-v0.1-build11`)
nie zmienia wymagań, tylko przenosi szczegóły STM32 do przykładów
i `docs/platforms/st/stm32l4/`; przegląd obowiązuje bez zmian. Pozycje rozstrzygane czarną skrzynką potwierdzi
`canconf` 1.2.0 na sprzęcie: polecenie i miejsce na raport są w ostatniej sekcji.

Oznaczenia:
- **OK** — sprawdzone w kodzie lub narzędziem;
- **SPRZĘT** — do potwierdzenia na żywym węźle;
- **n/d** — nie dotyczy sondy.

## Warstwa uniwersalna

| Pozycja | Stan | Dowód |
|---|---|---|
| `CAPABILITIES` = zaimplementowane, komendy odpowiadają | OK, SPRZĘT | `NODE_CAPABILITIES` w `node_app.h` = 0x004037FF: TELEMETRY, SENSORS, PARAMS_NV, RTC, BOOTLOADER, LIST_PARAMS, LIST_CHANNELS, COUNTERS, CAL_LOCK, ADDR_CONFLICT_DETECT, STATUS_EXT, SELF_TEST, TIME_SYNC, CAL_POINT. `RADIOMETRY` jest w `device.yaml`, ale nie jest zgłaszana do E3 (ADR 0001 CanBusCommon) |
| `GET_INFO` 28 B, bufor zerowany | OK | `cmd_get_info`: `memset` przed wypełnieniem |
| `DEVICE_TYPE`/profil/zdolności zgodne z rejestrem | OK | walidator 94/94 (z kontrolami Huba), `device_types.yaml` 0x0004 |
| `GET_STATUS` 7 B w jednej ramce | OK | `wsc_status_snapshot`, `MPC_STATUS_LEN` |
| `RESET`/`ENTER_BOOTLOADER`/`LOAD_DEFAULTS` z bajtem zabezpieczającym | OK | `node_cmd.c`: `MPC_GUARD_*`, inaczej `ERR_BAD_PARAM` |
| `WRITE_PARAM` kalibracyjnego przy `CAL_LOCK` = 1 → `ERR_READONLY` | OK | `node_cmd.c` (flaga `MPC_PFLAG_CALIBRATION`) |
| Granice w dziedzinie typu (WR-010) | OK, SPRZĘT | wspólny `wsc_config` (porównanie u32 bez znaku); `ALARM_DOSE` 4 000 000 000, `CAL_DATE` |
| Brak odpowiedzi na `SET_TIME_SYNC` | OK | `node_cmd.c` → `node_app_time_sync_rx`, bez `node_tx_response` |
| `GET_STATUS_EXT` 13 B, `TIME_SOURCE`/`TIME_AGE_S` jawnie; `TIME_SOURCE` = 0xFF ⇔ `ERR2.TIME_UNSYNCED` | OK | `node_app_status_ext`: oba pola z `wsc_timesync`; `TIME_UNSYNCED` liczone z `wsc_timesync_source() == 0xFF` (ręczne `SET_TIME` flagi nie kasuje) |
| Odbiornik czasu: `ARG`, reguła wyboru, `TIME_SYNCED` | OK, SPRZĘT | `wsc_timesync`; bit `TIME_SYNCED` w `task_heartbeat`; zapis MCP79410 na pełnej sekundzie |
| Wzorzec czasu (`TIME_SOURCE`) | n/d | sonda nie jest wzorcem |
| `CAL_POINT` 0x23, kolejność błędów, `CAL_DATE` 0x0D (CAL-001…004) | OK, SPRZĘT | wspólny `wsc_cal`; `calibration_channels` w `device.yaml` |
| Kanały telemetrii z rejestru wielkości | OK | walidator |
| `LIST_SENSORS` a czujniki zadeklarowane | SPRZĘT | `GM_TUBE` zgłaszany jako `ABSENT` do E5: na płytce E1 nie ma tuby (stan prawdziwy). Jeśli canconf uzna to za FAIL, odnotować w raporcie jako stan etapu |

## Warstwa transportowa

| Pozycja | Stan | Dowód |
|---|---|---|
| Segment `STREAM` czeka na miejsce w kolejce | OK | `node_tx_stream_seg` → `wsc_can_send_wait` (z odświeżaniem IWDG) |
| `TransmitFifoPriority` | OK | `main.c`: `hcan1.Init.TransmitFifoPriority = ENABLE` |
| Automatyczna retransmisja (ADR 0008) | OK | aplikacja: `AutoRetransmission = ENABLE`; bootloader: `ENABLE` w `main.c`, wymuszane też przez wspólne `bl_can.c` |
| Asembler hosta (kolejność, braki) | n/d | dotyczy hosta (CanSensorHub, canconf) |
| Licznik sekwencji telemetrii wg pozycji kanału | OK | `task_telemetry`: `s_seq[i]` |
| Węzeł bez potwierdzeń — tryb „sam” (ADR 0013) | OK, SPRZĘT | od build 9: wspólny `wsc_can` (podmoduł `86880b8`), sonda = HEARTBEAT, okres `HEARTBEAT_PERIOD` − 200 ms, telemetria wstrzymana z rosnącym SEQ, HEARTBEAT po `wsc_can_take_back()` ([ADR 0005](adr/0005-wezel-sam-na-magistrali.md)) |

## Numery i rejestry

| Pozycja | Stan | Dowód |
|---|---|---|
| Brak numerów wycofanych | OK | walidator |
| Brak opcode aplikacji w 0x70–0x7F | OK | komendy urządzenia 0x80–0x82 |
| Walidator dla całej magistrali | OK | 94/94 z katalogu CanBusCommon (z kontrolami Huba); ostrzeżenie u32 > `INT32_MAX` obsłużone (wiersz WR-010) |

## Bootloader

| Pozycja | Stan | Dowód |
|---|---|---|
| Narzędzie hosta obsługuje kontrakt 1.0 | n/d | dotyczy hosta |
| Wspólne źródła bez zmian, `bl_core_run(&hcan1)`, bez USART | OK | `CanGeigerProbe_BL`: folder połączony `Core/Common` → `common/platforms/st/stm32l4/bootloader` (od 2026-12-15; obraz z nowej ścieżki bajtowo identyczny), `main.c` woła `bl_core_run`; w `.ioc` nie ma USART (zostały tylko pola częstotliwości RCC) |
| Taktowanie bitu przy zegarze RC (ADR 0009) | OK | bootloader: BS1 5 / BS2 2 / SJW 2 z `.ioc`, wymuszane też przez `bl_can.c`; aplikacja od build 8: `can_bit_timing()` w `node_app.c` przed `HAL_CAN_Start` |
| Okno „knock” tylko opcode 0x70–0x7F | OK | wspólne źródła bootloadera |
| Długość obrazu wielokrotnością 8 B | OK | `archive_release.py` dopełnia (build 8: app_len w MANIFEST) |
| Odrzucenie obrazu o złym `DEVICE_TYPE` przed kasowaniem | n/d | dotyczy narzędzia hosta |

## Wersjonowanie

| Pozycja | Stan | Dowód |
|---|---|---|
| `BUILD_REVISION` podnoszony przed każdą budową do wgrania | OK | `build_revision` 3…8, każdy obraz w `releases/` |
| Archiwum porównuje `.bin`/`.hex`, manifest zgodny | OK | `common/tools/archive_release.py` |

## Weryfikacja końcowa

| Pozycja | Stan | Dowód |
|---|---|---|
| `generate.py --check` | OK | pliki generowane aktualne |
| `canconf run` → ZGODNY | OK | build 9, canconf 1.3.0: 0 FAIL, werdykt ZGODNY Z ZASTRZEŻENIAMI (jedyny WARN `CHN-005` to ograniczenie testera); przebieg 2 niżej. Build 8: FAIL `TLM-005` był artefaktem (przebieg 1) |
| `tools/test_host_codec.py` | n/d | test repozytorium CanBusCommon |
| Procedura odbiorcza na sprzęcie | SPRZĘT | lista kontrolna z `docs/ETAPY.md`, krok 2.9 |

### Badanie na sprzęcie

```
cd common/tools/conformance
python -m canconf run --port COM5 --node 0x30 --level full
```

Poziom `full` zmienia konfigurację (migawka i przywrócenie parametrów
kalibracyjnych przy CAL-004). Po badaniu: `READ_PARAM` `CAL_LOCK` = 1.

#### Przebieg 1 — 2026-12-14, `app-v0.0-build8`

- Raport lokalny: `releases/raport-app-v0.0-build8/2026-12-14_CanGeigerProbe_0x30.*` (poza git).
- Przebieg: canconf 1.2.0, slcan COM29, 500 kbit/s, poziom `full`, na magistrali tylko sonda.
- Wynik: **NIEZGODNY**: 105 PASS, 1 FAIL, 1 WARN, 11 SKIP, 8 INFO.
- Odczyt: `CAPABILITIES` 0x004037FF, firmware 0.0 build 8, UID `2D004F000951353336383439`.

| Kontrola | Werdykt | Ocena |
|---|---|---|
| `TLM-005` licznik sekwencji | FAIL | **Artefakt rozpoczęcia badania, nie błąd firmware.** Przed otwarciem adaptera sonda była sama na magistrali i żadna ramka nie dostawała ACK. Pierwsza ramka telemetrii była retransmitowana bez końca, a następne zapełniły bufor nadawczy: 15 miejsc w kolejce `wsc_can` (`WSC_CAN_TX_DEPTH` 16) i 3 skrzynki nadawcze, razem 18 ramek. `wsc_can_send` przy pełnej kolejce porzuca nowe ramki i zlicza je w `can_drop`. Po otwarciu adaptera w pierwszych 7,4 ms przyszło dokładnie 18 starych ramek: 8×SEQ 0x4D, 8×0x4E i 2×0x4F (przy okresie telemetrii 2 s). Pierwsza ramka bieżąca przyszła w 966 ms z SEQ 0x5C. Luka 79→92 to 13 cykli porzuconych przy braku ACK, a licznik poprawnie ją sygnalizuje. Licznik jest indeksowany pozycją kanału (`s_seq[i]`), a przez kolejne 89 okresów ciągłość jest pełna, także po restarcie w 6 s (BOOT, SEQ od 0) |
| `CHN-005` READ_AVG a telemetria | WARN | Oba odczyty mają to samo źródło (`node_app_channel_value` → `node_adc_get`). Różnica w `SUPPLY_CURRENT` (6,95 mA w READ_AVG wobec 3,25 mA w ostatniej telemetrii) jest fizyczna: przy intensywnym nadawaniu podczas badania transceiver CAN pobiera więcej prądu. W telemetrii z samego badania jest 6,95–7,06 mA, w spoczynku stale 3,1–3,3 mA, a w ramce sprzed ACK (ciągła retransmisja) 13,4 mA. Potwierdzone przez operatora: po badaniu, gdy sonda została sama na magistrali, prąd wzrósł powyżej 12 mA, a po podłączeniu CanSensorHub (ACK) wrócił do ok. 3 mA |
| `TIM-001` max 230 ms | INFO | `SELF_TEST` (pełny CRC flash i March SRAM). Standard nie ustala limitu |
| `TIM-006` 1 przekroczenie limitu | INFO | sonda obecności `SET_TIME_SYNC`: brak odpowiedzi jest wymagany |
| `CAL-004` | SKIP | wymaga `CAL_LOCK` = 0 ustawionego przez operatora |
| `SYN-001…005` | SKIP | sonda nie jest wzorcem czasu (n/d) |
| `PAR-011`, `SEN-010`, `TLM-006`, `TLM-008`, `EVT-006`, `WR-004` | SKIP | nie dotyczy tej konfiguracji |

`LIST_SENSORS` z `GM_TUBE` = `ABSENT` przeszedł bez uwag.

Od build 9 sonda nie gromadzi zaległości (tryb „sam”, ADR 0013), a canconf 1.3.0 rozpoznaje paczkę zaległych ramek na początku sesji. Powtórka na build 9 nie wymaga już drugiego węzła, choć drugi węzeł nadal jest wskazany dla grupy ADR.

Pierwotne zalecenie (build 8): przebieg bez starych ramek w buforze nadawczym sondy. Na
przykład drugi węzeł (MPSWP/MPCC) na magistrali przez cały czas, albo
uruchomienie canconf najpóźniej ok. 4 s po włączeniu zasilania sondy, zanim
kolejka zdąży się przepełnić. Przy okazji `CAL_LOCK` = 0 przed badaniem, żeby
objąć `CAL-004`, i `CAL_LOCK` = 1 po nim.

#### Przebieg 2 — 2026-12-14 23:30, `app-v0.0-build9`

- Raport lokalny: `releases/raport-app-v0.0-build9/` (poza git).
- Przebieg: canconf 1.3.0, slcan COM29, 500 kbit/s, poziom `full`, na magistrali tylko sonda.
- Wynik: **ZGODNY Z ZASTRZEŻENIAMI**: 106 PASS, 0 FAIL, 1 WARN, 11 SKIP, 8 INFO.

| Kontrola | Werdykt | Ocena |
|---|---|---|
| `TLM-005` licznik sekwencji | PASS | Licznik ciągły na 8 kanałach, a jedyne nieciągłości to restart (BOOT). Na początku zapisu nie ma paczki zaległych ramek. Pierwszą ramką od sondy jest HEARTBEAT (uptime 122 s) nadany zaraz po wyjściu z trybu „sam” (ADR 0005 / ADR 0013), co potwierdza działanie trybu na sprzęcie |
| `CHN-005` READ_AVG a telemetria | WARN | Ograniczenie testera. canconf zestawia READ_AVG z ok. 1 s z **ostatnią** ramką telemetrii z całej sesji (3 min). `MCU_TEMP` 26,33 °C (READ_AVG, 947 ms) wobec 25,91 °C na końcu sesji, przy czym telemetria najbliższa w czasie (1121 ms) to 26,33 °C, wartość równa. `SUPPLY_CURRENT` 3,21 / 3,23 mA, czyli w build 9 bez wzrostu prądu w czasie badania. Zgłoszone do CanBusCommon (`2026-12-15-CanGeigerProbe-canconf-chn005.md`), poprawione w canconf 1.3.1 (`531117b`, podmoduł podbity 2026-12-15) |
| `TIM-001` max 232 ms | INFO | `SELF_TEST`, jak w przebiegu 1 |
| `CAL-004` | SKIP | `CAL_LOCK` = 1 w czasie badania |
| pozostałe SKIP | SKIP | jak w przebiegu 1 (n/d dla tej konfiguracji) |
