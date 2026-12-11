# Diagnostica buzzer e orientamento del T90B

> **Indice:** [docs/README.md](../README.md) · **Correlati:** [release.md](release.md) (pinout e bootloader) · [ui-and-menu.md](ui-and-menu.md) (UI e impostazioni)

Il target `buzzer-test` genera un firmware diagnostico separato per provare il buzzer, l'accelerometro e la rotazione del display sul T90B. La build usa `T90B_HEATER_ENABLED=0` e `T90B_HEATER_OFF_TEST=1` per tenere l'uscita del riscaldatore forzata al livello di spegnimento. Il codice diagnostico salta la negoziazione della tensione massima USB-PD.

## Compilazione e flash

Dalla radice del repository, con la toolchain ARM, Python 3 e `uv` disponibili:

```sh
make -C firmware buzzer-test
make -C firmware test
```

Il pacchetto da flashare è `firmware/build/buzzer-test/t90b.atk`. Scollega il saldatore e tieni premuto **B** mentre ricolleghi il cavo USB dati. Quando appare `Upgrade...`, esegui:

```sh
uv run --with hidapi python3 firmware/tools/flash_atk.py --info
uv run --with hidapi python3 firmware/tools/flash_atk.py --flash firmware/build/buzzer-test/t90b.atk --yes
```

Il caricamento è confermato da `END_DATA: 00`, `SET_BOOT: 00` e `Flash complete.` Se la lettura HID fallisce durante il trasferimento, verifica che il dispositivo risponda in modalità bootloader e rilancia il flash. Per tornare al firmware originale, usa `./scripts/flash-original.sh` con il pacchetto stock `t90.atk` nella radice del repository.

## Comandi e verifica sul dispositivo

| Comando | Risultato |
| --- | --- |
| Premi e rilascia **A** | Un beep a 2,7 kHz per 100 ms |
| Premi e rilascia **B** | Due beep da 100 ms separati da 100 ms di silenzio |
| Premi insieme **A + B** | Jingle arcade originale, con durata programmata di 18,06 s |
| Cambia orientamento con il display visibile | Rotazione a 0° o 180° dopo sei campioni concordi |

Il display mostra l'ultimo comando, `ACCEL 0` o `ACCEL 180`, lo stato `HEAT OFF` e le letture grezze firmate X, Y e Z. Se il sensore non risponde all'identificazione, appare `ACCEL NOT FOUND`.

## Pilotaggio del buzzer

La routine originale `0x0800e1f4` accede a TIM1. L'inizializzazione originale configura PA7 in AF5 e abilita l'uscita complementare TIM1_CH1N. La build diagnostica usa quella stessa uscita con PWM2 a circa il 50% di duty cycle e forza il livello inattivo durante le pause. Il riscaldatore usa PA0 in AF2 e un timer distinto a `0x40000000`.

Il loop di test avanza le note usando `board_millis()` e continua a leggere i pulsanti, aggiornare l'orientamento e ricaricare il watchdog durante la riproduzione. La sequenza arcade è definita in [main.c](../../firmware/src/main.c). Nella versione approvata, i tempi della sequenza arcade sono moltiplicati per quattro e ogni nota viene silenziata negli ultimi 70 ms del suo intervallo per separarla dalla successiva.

## Orientamento da accelerometro

Il QMA6100P risponde all'indirizzo I²C a 7 bit `0x12` su PB6 (SCL) e PB7 (SDA), con ID `0x90`. I tre assi sono letti come valori firmati a 14 bit. Il test campiona ogni 50 ms e aggiorna le letture visibili circa quattro volte al secondo.

Le foto hanno mostrato che la soglia sull'asse X lasciava il display a 180° anche quando il saldatore veniva girato nel verso opposto. Le foto 0742–0745 mostravano tutte il testo capovolto. Questi campioni spiegano il passaggio all'asse Y.

| Foto | X | Y | Z | Rotazione osservata | Rotazione attesa |
| --- | ---: | ---: | ---: | ---: | ---: |
| IMG_0741 | −331 | −4077 | −1147 | 180° | 180° |
| IMG_0742 | −329 | +4067 | −56 | 180° | 0° |
| IMG_0744 | −441 | +1817 | −3681 | 180° | 0° |

Con sei campioni consecutivi sotto `Y = -900` il display passa a 180°. Con sei campioni consecutivi sopra `Y = +900` torna a 0°. Tra le soglie conserva l'orientamento e azzera i contatori. La build diagnostica usa sempre questa taratura. Nel firmware custom **Settings → System → Rotate 180** parte su **Auto**.

## Risultati delle prove

- Sul T90B sono stati confermati il beep singolo, il doppio beep e la rotazione automatica dopo il passaggio all'asse Y.
- La prova musicale è partita con *We Wish You a Merry Christmas*, portata a circa 20,8 s. Il jingle arcade successivo è stato approvato dopo averne portato la durata programmata da 4,52 s a 18,06 s.
- La compilazione, le due configurazioni dei test host e il flash HID della build finale sono stati verificati. La resa acustica e la rotazione sono state confermate sul dispositivo durante le prove manuali.
