# Zgodność z CanBusCommon — przegląd ręczny (E2 krok 2.9)

Przegląd listy `common/CONFORMANCE.md` (rewizja 2.2, CanBusCommon `5bae98f`)
dla obrazu `app-v0.0-build8`. Pozycje rozstrzygane czarną skrzynką potwierdzi
`canconf` 1.2.0 na sprzęcie: polecenie i miejsce na raport są w ostatniej sekcji.

Oznaczenia:
- **OK** — sprawdzone w kodzie lub narzędziem;
- **SPRZĘT** — do potwierdzenia na żywym węźle;
- **n/d** — nie dotyczy sondy.

## Warstwa uniwersalna

| Pozycja | Stan | Dowód |
|---|---|---|
| `CAPABILITIES` = zaimplementowane, komendy odpowiadają | OK, SPRZĘT | `NODE_CAPABILITIES` w `node_app.h` = 0x005037DF: TELEMETRY, SENSORS, PARAMS_NV, RTC, BOOTLOADER, LIST_PARAMS, LIST_CHANNELS, COUNTERS, CAL_LOCK, ADDR_CONFLICT_DETECT, STATUS_EXT, SELF_TEST, TIME_SYNC, CAL_POINT. `RADIOMETRY` jest w `device.yaml`, ale nie jest zgłaszana do E3 (ADR 0001 CanBusCommon) |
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
| Wspólne źródła bez zmian, `bl_core_run(&hcan1)`, bez USART | OK | `CanGeigerProbe_BL`: folder połączony `Core/Common` → `common/bootloader`, `main.c` woła `bl_core_run`; w `.ioc` nie ma USART (zostały tylko pola częstotliwości RCC) |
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
| `canconf run` → ZGODNY | SPRZĘT | do wykonania; raport dołączyć tutaj |
| `tools/test_host_codec.py` | n/d | test repozytorium CanBusCommon |
| Procedura odbiorcza na sprzęcie | SPRZĘT | lista kontrolna z `docs/ETAPY.md`, krok 2.9 |

### Badanie na sprzęcie (do wykonania)

```
cd common/tools/conformance
python -m canconf run --port COM5 --node 0x30 --level full
```

Poziom `full` zmienia konfigurację (migawka i przywrócenie parametrów
kalibracyjnych przy CAL-004). Po badaniu: `READ_PARAM` `CAL_LOCK` = 1.

Raport: _(wkleić werdykt i listę FAIL/INFO)_
