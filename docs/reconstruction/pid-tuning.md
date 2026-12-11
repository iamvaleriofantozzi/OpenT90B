# Taratura del PID del riscaldatore sul T90B

> **Indice:** [docs/README.md](../README.md) · **Correlati:** [thermal-gates.md](thermal-gates.md) (gate di sicurezza) · [release.md](release.md) (bring-up hardware)

Il firmware custom regola la punta con un PID in `heater.c` (build `heater-presets`: `T90B_HEAT_PROBE=1`, `T90B_HEAT_TOGGLE_TEST=1`, `T90B_HEATER_ENABLED=1`, `T90B_HEAT_PRESETS=1`). Questa pagina ricostruisce i quattro difetti osservati sul dispositivo, le cause trovate e la taratura finale (v4), confermata in prova.

## Sintomi osservati e cause

| Sintomo sul dispositivo | Causa accertata |
| --- | --- |
| Il tip raggiunge ~388 °C su target 400 e non arriva mai | Il ceiling negli ultimi 20 °C partiva da zero (`err × 4%`) invece che dalla stima di hold: punto fisso a ~12 °C sotto target con l'integrale congelato dall'anti-windup |
| `HEAT ERR` con punta che passa da 396,3 a 414,8 °C in 329 ms | Salto fisicamente impossibile (~56 °C/s): spike ADC/innesco PWM su un singolo campione, privo di qualsiasi filtro, che raggiungeva direttamente il trip e il termine D |
| Overshoot a 406,9 °C → `ERR 01 LIMIT` | Il forecast di frenata usava il termine D filtrato a 750 ms: il rate di salita reale era sottostimato di ~4 volte, la frenata partiva tardi; il taglio secco a 0 sopra il target generava cadute libere e riaccensioni violente (risonanza con il ritardo del sensore e il calore immagazzinato nell'elemento) |
| Il tip supera 400 e si parcheggia fisso a 408-409 °C | Punto di equilibrio `ceiling(err) = hold reale`: a err −8,5 °C il ceiling dava ~19,5 %, ossia l'hold reale della punta a 408 °C. La stima `PID_HOLD_BIAS` (9 %/100 °C scalata linearmente → 45 % a 400 °C) era ~2,3 volte troppo alta: la perdita termica non è lineare nella temperatura |

## Architettura finale (v4)

Tutti i parametri sono in [heater.c](../../firmware/src/heater.c); lo stato in [t90b.h](../../firmware/include/t90b.h).

1. **Filtro anti-spike del sensore.** Un campione che dista più di 12 °C dall'ultimo valido viene trattenuto; se il campione successivo conferma lo spostamento viene accettato, altrimenti vale l'ultima lettura buona. Tre letture incoerenti di fila aprono `FAULT_SENSOR`. Il trip di sovratemperatura resta immediato sulla lettura confermata (~270 ms).
2. **Forecast con rate reale.** Stima EMA a 300 ms del rate di salita (dc/s), protetta dal filtro anti-spike, con compensazione del ritardo sensore+ADC (300 ms) e orizzonte 1,5-3 s proporzionale al rate. Serve alla guardia di frenata per gli arrivi veloci.
3. **Legge lineare nella banda ±20 °C dal preset** (sopra e sotto il target): `hold + 8%/°C di errore − 0,5% per dc/s di rate` (la frenata agisce solo sulle salite: le discese devono poter sottoscivare e riassestarsi). Nessun taglio netto sopra il target: lo shed continuo evita la risonanza caduta-riaccensione.
4. **Guardia di forecast solo fuori banda**: quando la traiettoria prevista attraversa la zona di guardia a più di 20 °C dal preset, taglio completo e rampa predisposta per ripartire dall'hold.
5. **Integrale bidirezionale limitato alla banda ±8 °C** (`KI` ×5, cap ±25 %): impara l'hold reale della punta, sopra o sotto la stima, senza avvelenare l'arrivo.
6. **Hold calibrato sul dato reale**: 4 %/100 °C → 20 % a 400 °C (vedi sotto il metodo).
7. **Margine di trip 10 °C** sopra il preset (410 su target 400; punta rated 450 °C): il limite è solo rete di sicurezza, la regolazione non lo tocca.

## Metodo di taratura dell'hold

Il punto di parcheggio a 408-409 °C fornisce la misura: in equilibrio `ceiling(err) = hold reale(T)`. Con il ceiling v3 (`45% + 0,3%/dc · err`) a err = −85 dc si aveva 19,5 % = hold reale a 408,5 °C, quindi hold reale a 400 °C ≈ 19 %. Il parametro passa da 45 % a 20 % (`PID_HOLD_BIAS 4 * PID_SCALE`, scalato con `(target-25)/75`). La pendenza di perdita reale della punta risulta ≈ 0,25 %/°C vicino a 400 °C.

Per ritrarare con una punta diversa: lascia raggiungere l'equilibrio in quiete, leggi la temperatura di parcheggio `T_eq` (se > target) e il duty in display `D_eq`; l'hold a 400 °C è circa `D_eq − 0,25 %/°C · (T_eq − 400)`; azzera `PID_HOLD_BIAS` a `hold_400 / 5`.

## Parametri correnti

| Parametro | Valore | Ruolo |
| --- | --- | --- |
| `PID_KP` / `PID_BOOST_KP` | 2 %/°C (fino a 20 °C) poi 32 %/°C | Avvicinamento lontano dal target |
| `PID_HOLD_BIAS` | 4 %/100 °C (20 % a 400 °C) | Stima feed-forward dell'hold |
| `PID_COAST_PCT_PER_C` | 8 %/°C | Pendenza della legge lineare in banda |
| `PID_BRAKE_PER_DC_RATE` | 0,5 % per dc/s | Frenata feed-forward sul rate di salita |
| `PID_I_BAND_DC` / `PID_KI_PER_SEC` | ±8 °C / 500 | Finestra e velocità dell'integrale |
| `PID_INTEGRAL_LIMIT` | ±25 % | Corsa dell'integrale |
| `PID_RATE_FILTER_MS` / `PID_SENSOR_DELAY_MS` | 300 / 300 ms | EMA del rate e compensazione ritardo |
| `PID_COAST_GUARD_DC` | 15 dc | Guardia di frenata fuori banda |
| `SENSOR_SPIKE_DC` / `_CONFIRM` | 12 °C / 6 °C | Filtro anti-spike |
| `THERMAL_TRIP_MARGIN_DC` | 10 °C | Margine del trip di sicurezza |

## Verifica

- **Host** (`make -C firmware test`, tre binari): replay della traccia registrata con lo spike 4148 (non deve trip-pare), overtemp confermato da doppio campione (deve trip-pare), no-stall a 4 °C dal target (duty ≈ 25-52 %). Il sorgente è [test_preset_approach.c](../../firmware/tests/test_preset_approach.c).
- **Pianta termica simulata** compilata contro il vero `heater.c`, calibrata sui dati del dispositivo (hold reale 18,7 % a 400 °C, coda elemento→punta, ritardo sensore 200-300 ms):

| Scenario | Media | Picco |
| --- | ---: | ---: |
| 400 °C, tre varianti di lag | 400,10 °C | 400,13 °C |
| 400 °C, lag brutale (k1 = 1,2, delay 300 ms) | 400,06 °C | 400,13 °C |
| 300 °C | 300,09 °C | 300,11 °C |
| 350 °C | 350,03 °C | 350,07 °C |
| Punta con perdita doppia (stress) | 397,7 °C | 397,8 °C |

- **Dispositivo**: arrivo e mantenimento a 400 °C confermati in prova manuale dopo il flash della v4.

## Limiti noti

- Una punta con perdita molto diversa (stress: hold doppio) si assesta ~2,3 °C sotto target: fuori dalla banda dell'integrale il ceiling vincola la convergenza. Ritoccare `PID_HOLD_BIAS` con il metodo sopra.
- Il filtro anti-spike trattiene una lettura per un campione (~270 ms): le transizioni vere attraversano comunque la conferma, ma la prima lettura dopo un salto reale arriva con un campione di ritardo.
