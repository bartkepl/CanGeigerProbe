# ADR 0005 — Węzeł sam na magistrali (brak ACK)

**Stan:** przyjęta; zrealizowana 2026-12-15 przez ADR 0013 CanBusCommon (`app-v0.0-build9`)
**Data:** 2026-12-14
**Dotyczy:** nadawanie CAN (`wsc_can`), telemetria, pobór prądu (ADR 0002),
CanBusCommon ADR 0008 (obowiązkowa automatyczna retransmisja)

## Kontekst

Badanie canconf 2026-12-14 (`app-v0.0-build8`, [ZGODNOSC.md](../ZGODNOSC.md))
i obserwacja operatora:

- Sonda sama na magistrali (żaden węzeł nie daje ACK) pobiera **ponad 12 mA**,
  a prąd się waha. Po podłączeniu CanSensorHub wraca do ok. **3 mA**.
- Przyczyna: automatyczna retransmisja (NART = 0, wymagana przez ADR 0008
  CanBusCommon) ponawia ramkę bez ACK bez końca.
  - Kontroler dochodzi do stanu error-passive i tam zostaje. Brak ACK
    w stanie error-passive nie podnosi TEC, więc nie ma bus-off.
  - Magistrala jest zajęta niemal w 100 %, a ATA6561 przez znaczną część
    czasu nadaje stan dominujący na terminację. Prąd zależy od układu bitów
    ponawianej ramki, stąd wahania.
- Kolejka nadawcza (15 ramek i 3 skrzynki) zapełnia się, a nowsze ramki są
  porzucane.
  - Po pojawieniu się odbiorcy na magistralę trafia najpierw 18 ramek
    sprzed kilkudziesięciu sekund.
  - canconf zgłasza z tego powodu FAIL `TLM-005`.

Stan „sam na magistrali” zdarza się przy uruchamianiu, przy odłączonym
przewodzie i przy awarii pozostałych węzłów. Węzeł nie może wtedy pobierać
4 razy więcej prądu niż w pracy.

## Rozważane warianty

1. **Zostawić.** Zachowanie zgodne z ADR 0008, ale z czterokrotnym wzrostem
   prądu i zajętą magistralą. Odrzucone.
2. **NART = 1 (bez automatycznej retransmisji).** Narusza ADR 0008
   i traci ramki przy chwilowych błędach. Odrzucone.
3. **Tryb „sam”: wykrycie braku ACK, przerwanie nadawania, rzadkie
   sondowanie.** Przyjęte.
4. **Dodatkowo transceiver w standby (`CAN_STBY`, PA9) w trybie „sam”.**
   Odłożone do pomiaru w E1. Zmienia ADR 0002. Pierwsza ramka od
   pojawiającego się hosta przepada.

## Decyzja

1. **Wykrycie:** ostatni błąd = brak ACK (ESR.LEC = 011) i stan error-passive
   (ESR.EPVF). Przy 500 kbit/s następuje kilka milisekund po pierwszej
   nieudanej ramce.
2. **Reakcja:**
   - anulowanie ramek we wszystkich skrzynkach nadawczych (TSR.ABRQx), więc
     magistrala cichnie od razu;
   - opróżnienie kolejki programowej, bo stare ramki nie mają wartości;
   - wstrzymanie telemetrii.

   Porzucone ramki są liczone w `TX_DROPPED`. Licznik SEQ rośnie dalej, więc
   po powrocie luka uczciwie pokazuje stratę.
3. **Sondowanie:** co 5 s jedna ramka (HEARTBEAT). Bez ACK w ciągu ok. 3 ms
   jest anulowana. Średni koszt to poniżej 0,05 mA.
4. **Powrót:** ramka nadana z ACK (TSR.TXOKx) albo dowolna ramka odebrana
   z magistrali. Sonda wraca wtedy natychmiast do zwykłej pracy.
5. **Bez zmian:** NART = 0 (ADR 0008), format ramek, CAPABILITIES.
   Odpowiedzi na zapytania pojawiają się tylko wtedy, gdy jest nadawca
   zapytania, a więc i ACK.
6. **Realizacja we wspólnej bazie** (`wsc_can`, po ADR 0012 CanBusCommon
   `platforms/st/stm32l4/`), tak żeby skorzystały też CanGnssNode, MPCC
   i MPSWP. Regułę zachowania na magistrali zgłoszono do standardu:
   `CanBusCommon/.local/zgloszenia/2026-12-14-CanGeigerProbe-wezel-sam-na-magistrali.md`.
   Jeśli CanBusCommon odrzuci zgłoszenie albo je odłoży, sonda dostaje
   lokalną kopię `wsc_can` z tym trybem.

> **Realizacja 2026-12-15 (build 9).** CanBusCommon przyjął zgłoszenie
> w całości jako ADR 0013 (`0842e32`, `1a8a920`, canconf 1.3.0 `86880b8`).
> Jedna zmiana: okres sondy to bieżący `HEARTBEAT_PERIOD` zamiast stałych
> 5 s, a sondą jest ramka HEARTBEAT. W sondzie:
> - `wsc_can_set_probe_period(HEARTBEAT_PERIOD − 200 ms)`: zapas, bo HEARTBEAT
>   wychodzi kilka ms po starcie zadania (`lse_trim`), a `wsc_can` przepuszcza
>   sondę dopiero po pełnym okresie;
> - w trybie „sam” telemetria nie jest nadawana, ale SEQ rośnie;
> - po `wsc_can_take_back()` HEARTBEAT od razu.
>
> Wyjście przez RX obejmuje tylko ramki przechodzące przez filtr sprzętowy
> (własny `NODE` albo 0xFF). Ruch innych węzłów kończy tryb najpóźniej przy
> następnej sondzie, czyli po ≤ `HEARTBEAT_PERIOD`.

## Konsekwencje

- Cel: prąd sondy samej na magistrali ok. 3 mA, bez wahań. Do listy
  odbiorczej dochodzi pomiar w tym stanie i powrót po podłączeniu Huba.
- Po pojawieniu się odbiorcy nie dociera paczka starych ramek, więc
  canconf nie widzi ich na początku sesji.
- Badanie canconf do `app-v0.1` nie czeka na tę zmianę. Wystarczy przebieg
  z drugim węzłem na magistrali (ZGODNOSC.md).
