# Chaospendel

**[Lichtsteuerung öffnen](https://danielwaechter.github.io/Chaospendel/)** · [Hardware und Firmware](Hardware.md) · [App-Code](docs/) · [Arduino-Code](Pendel_LED_Nachlauf/)

Steuere sieben LEDs mit Bewegung, Schall und Bluetooth. Du kannst alle elf Effekte direkt im Browser ausprobieren. Ohne verbundenes Pendel simuliert die Vorschau Bewegung und Schall.

[![QR-Code zur Lichtsteuerung](QR.svg)](https://danielwaechter.github.io/Chaospendel/)

## Auf dem Natel einrichten

- **Android** – Öffne den Link in Chrome. Tippe in «Auf dem Natel installieren» auf «App installieren», falls angeboten. Alternativ findest du im Chrome-Menü ⋮ «Zum Startbildschirm hinzufügen» und «Installieren». [Chrome-Hilfe](https://support.google.com/chrome/answer/9658361?hl=de&co=GENIE.Platform%3DAndroid)
- **iPhone** – Installiere [Bluefy](https://apps.apple.com/ch/app/bluefy-web-ble-browser/id1492822055). Kopiere die App-Adresse und öffne sie in Bluefy. Erlaube Bluetooth und speichere die Seite dort als Lesezeichen. Ein Safari-Symbol auf dem Home-Bildschirm reicht für die Bluetooth-Steuerung nicht aus.
- **Computer** – Öffne den Link in Chrome oder Edge mit Bluetooth.

## Erster Test

1. Schalte Bluetooth ein und trenne bestehende Verbindungen zum Pendel, auch in Bluefruit Connect.
2. Bewege das Pendel kurz. Tippe auf «Verbinden» und wähle «Chaospendel».
3. Wähle «Puls Farbe» und prüfe den echten Ring. Stelle die Helligkeit und das Effekttempo ein.
4. Probiere «Tempo weiss» beim Schwingen aus. Die beiden Schallmodi reagieren auf das Mikrofon am Pendel. Das Natel braucht dafür keinen Mikrofonzugriff.

Ein kurzer Tastendruck am wachen Pendel wechselt den Modus. Fünf Sekunden gedrückt halten startet das Gerät neu und setzt die Einstellungen zurück.

**Das Licht geht aus?** Der Nachlauf beträgt 5 bis 60 Sekunden. Nach 1 bis 30 Minuten ohne Bewegung geht das Pendel in Ruhe und trennt Bluetooth. Bewege es erneut und verbinde es wieder. Bleiben die LEDs dunkel, prüfe den Akku. Die Anzeige ist nur bei angeschlossenem BAT-Eingang aussagekräftig.

**Ohne Internet unterwegs?** Warte beim ersten Öffnen auf «Offline-Kopie bereit». Teste im selben Browser mit ausgeschaltetem WLAN und mobilen Daten, Bluetooth bleibt an. Falls der Browser die Kopie entfernt, lade die Seite erneut mit Internetzugang.

## Eigene Kopie

Die Web-App liegt vollständig in docs und braucht keinen Build. Für GitHub Pages unter Settings → Pages «Deploy from a branch», KOBO und /docs wählen. Bei einer eigenen Adresse die Links und den QR-Code anpassen. Für einen lokalen Test im Ordner docs «python -m http.server 8000» starten und auf demselben Computer http://localhost:8000/ öffnen. Auf dem Natel die HTTPS-Adresse verwenden.

