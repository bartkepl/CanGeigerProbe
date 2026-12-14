# Rejestr decyzji (ADR)

Decyzje projektowe dotyczące wyłącznie tego repozytorium. Decyzje obejmujące
kilka repozytoriów rodziny zapisywane są w `common/docs/adr`.

Format: nagłówek z numerem, **Stan / Data / Dotyczy**, Kontekst, Rozważane
warianty, Decyzja, Konsekwencje.

| Nr | Tytuł | Stan |
|---|---|---|
| [0001](0001-bootloader-bez-uart.md) | Bootloader bez transportu UART | zastąpiona przez CanBusCommon ADR 0006 |
| [0002](0002-strategia-poboru-pradu.md) | Strategia poboru prądu przy stałym nasłuchu magistrali | przyjęta; R18 i budżet do potwierdzenia w E1 |
| [0003](0003-bezpieczenstwo-generatora-hv.md) | Bezpieczeństwo generatora HV | przyjęta (mechanizmy); wartości w E4 |
| [0004](0004-kalibracja-torow-mcu.md) | Kalibracja torów pomiarowych MCU (`CAL_POINT`, `CAL_DATE`, sonda HV) | przyjęta; protokół → ADR 0010 CanBusCommon |
| [0005](0005-wezel-sam-na-magistrali.md) | Węzeł sam na magistrali (brak ACK): przerwanie nadawania, sondowanie co 5 s | przyjęta; zrealizowana przez ADR 0013 CanBusCommon (build 9) |

Decyzje warstwy wspólnej, z których węzeł korzysta wprost:
ADR 0006 CanBusCommon (bootloader wyłącznie CAN), ADR 0007 CanBusCommon
(wspólna oś czasu — sonda jako odbiorca poziomu 1) i ADR 0008 CanBusCommon
(obowiązkowa automatyczna retransmisja CAN).
