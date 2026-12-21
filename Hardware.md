# Elektronik und Inbetriebnahme

[Zur Anleitung](README.md) · [Sketch](Pendel_LED_Nachlauf/Pendel_LED_Nachlauf.ino) · [Akkuschutz](Pendel_LED_Nachlauf/Akkuschutz.h)

## Bauteile und Anschlüsse

Der Aufbau verwendet einen Seeed Studio XIAO nRF52840 Sense mit Bewegungssensor und Mikrofon, einen Soldered Ring7 mit sieben adressierbaren RGB-LEDs (GRB, 800 kHz), einen Schliesser und einen DFRobot FIT0471 als 5-V-Wandler.

| Anschluss | Verbindung |
| --- | --- |
| D2 | Datenleitung über 330 Ω an DIN des Rings, DOUT bleibt frei |
| D3 | Taster gegen GND, interner Pull-up aktiv |
| D1 | frei |
| FIT0471 Ausgang | 5 V an VCC des Rings, gemeinsame Masse mit Ring und XIAO |
| Am Ring | 1000 µF Elko, mindestens 6,3 V, Plus an VCC und Minus an GND |
| Autonomer Betrieb | Geschützter 1S-LiPo (3,7 V nominal) über Y-Abzweig an BAT+/BAT− des XIAO und IN+/IN− des FIT0471 |

Der Prototyp führt D2 direkt über den Widerstand zum Ring. Für einen zuverlässigen Nachbau mit 5-V-LEDs empfiehlt [Adafruit](https://learn.adafruit.com/adafruit-neopixel-uberguide/best-practices) einen Pegelwandler wie den 74AHCT125 zwischen 3,3-V-Ausgang und Widerstand. Den Widerstand nahe DIN montieren.

**Stromlos verdrahten.** Vor dem Anschliessen Polarität, Kurzschlüsse und die Ausgangsspannung des Wandlers prüfen. Den 5-V-Ausgang vom BAT-Anschluss und von USB-5-V getrennt halten. Die folgenden Tests verwenden keinen Qi-Empfänger. [Board-Dokumentation von Seeed](https://wiki.seeedstudio.com/XIAO_BLE/)

## Firmware laden

1. Das Projekt über Code → Download ZIP herunterladen und entpacken. Beide Dateien im Ordner Pendel_LED_Nachlauf zusammenlassen.
2. In der [Arduino IDE 2](https://www.arduino.cc/en/software/) unter Voreinstellungen bei den zusätzlichen Boardverwalter-URLs diese Zeile ergänzen.

   https://files.seeedstudio.com/arduino/package_seeeduino_boards_index.json

3. Im Boardverwalter **Seeed nRF52 Boards 1.1.13** installieren und **Seeed XIAO nRF52840 Sense** wählen. Der Sketch nutzt Bluefruit aus diesem Paket. Die mbed-Variante ist dafür ungeeignet.
4. Im Bibliotheksverwalter **Adafruit NeoPixel 1.16.0** und **Seeed Arduino LSM6DS3 2.0.8** installieren.
5. Pendel_LED_Nachlauf.ino öffnen. Für die Programmierung den XIAO allein per USB-C-Datenkabel anschliessen, Port auswählen, prüfen und hochladen. Danach USB trennen und den Aufbau stromlos fertigstellen.
6. Für den autonomen Test den Akku verbinden. Beim Start das Pendel kurz ruhig halten, danach bewegen und [mit der App verbinden](README.md#erster-test).

Der Sketch wurde mit den genannten Versionen kompiliert. Die Montage geht von der mittleren LED als LED 1 und LED 2 rechts aus. Bei gedrehtem Einbau RING_VERSATZ_GRAD in Schritten von 60° anpassen und erneut hochladen.

## Akku und Ruhemodus

Der FIT0471 versorgt den Ring dauerhaft. Auch bei dunklen LEDs kann Strom fliessen. Für längere Lagerung den Akku trennen. Die Firmware dimmt bei höchstens 3,65 V und sperrt das Licht bei höchstens 3,55 V. Sie ersetzt keine Schutzschaltung. Bei reinem USB-Betrieb ohne angeschlossenen BAT-Eingang kann der XIAO einen separaten Ring-Akku nicht überwachen.
