# GruClock installieren (von der Original-Firmware aus)

Diese Anleitung bringt einen **GeekMagic SmallTV-Ultra mit Original-Firmware** auf GruClock, komplett über WLAN, ohne Löten, ohne USB-Adapter und ohne Programmierkenntnisse. Dauer: etwa 10 Minuten.

So wurde GruClock selbst installiert: Original-Firmware `Ultra-V9.0.54` → GruClock.

---

## Was du brauchst

- Einen **GeekMagic SmallTV-Ultra**, der mit der Original-Firmware schon in deinem WLAN läuft
- Einen **PC oder Laptop mit WLAN** (ein Handy geht auch, dann müssen die Dateien auf dem Handy liegen)
- Die zwei Dateien aus dem neuesten **[Release](../../../releases/latest)**:
  - `gruclock-<version>-firmware.bin`: das Programm (ca. 480 KB)
  - `gruclock-<version>-littlefs.bin`: das Dateisystem mit dem Web-Interface (genau 3.121.152 Bytes)
- Das Passwort des WLANs, das die Uhr während der Einrichtung aufmacht: **`$str0ngPa$$w0rd`** (mit den Dollarzeichen)

> **Wichtig:** Dein Heim-WLAN muss **2,4 GHz** können. Der ESP8266 in der Uhr kennt kein 5 GHz.

---

## Schritt 1: Modell prüfen

GruClock ist **nur** für den **SmallTV-Ultra** gebaut.

- Beim Einschalten zeigt die Original-Firmware unten **`GeekMagic Ultra-V9.x.xx`**, oder
- im Browser liefert `http://<IP-der-Uhr>/v.json` die Antwort `{"m": "SmallTV-Ultra","v":"Ultra-V9.0.xx"}`.

Steht dort `Pro` oder ein anderes Modell: **nicht weitermachen.**

## Schritt 2: IP-Adresse der Uhr finden

Die Uhr muss mit der Original-Firmware in deinem WLAN sein. Ihre IP-Adresse (z. B. `192.168.0.123`) findest du

- in der Geräteliste deines Routers (Name meist `ESP-…` oder ähnlich), oder
- im Web-Interface bzw. auf dem Display der Original-Firmware.

Test: `http://<IP-der-Uhr>/` im Browser öffnen. Es erscheint die Einstellungsseite der Original-Firmware.

## Schritt 3 (empfohlen): Original sichern

Willst du später zur Original-Firmware zurück, sichere jetzt die Dateien der Uhr. Dazu gehören Schriften, Wetter-Icons, deine Bilder und GIFs. Das braucht Python 3 und ändert nichts an der Uhr:

```
python tools/backup_stock.py <IP-der-Uhr>
```

Die Original-Firmware selbst gibt es jederzeit beim Hersteller: [GeekMagicClock/smalltv-ultra](https://github.com/GeekMagicClock/smalltv-ultra). Wie der Rückweg geht, steht in [RECOVERY.md](RECOVERY.md).

## Schritt 4: GruClock-Firmware hochladen

1. Im Browser **`http://<IP-der-Uhr>/update`** öffnen. Das ist die Update-Seite der Original-Firmware („PLEASE CHECK PRODUCT MODEL BEFORE UPDATE“).
2. Bei **Firmware** die Datei **`gruclock-<version>-firmware.bin`** auswählen.
3. **Update** klicken.
4. Warten, bis **„Update Success! Rebooting...“** erscheint (ca. 10–20 Sekunden).

> ⚠️ Die Uhr während eines Updates **nicht vom Strom trennen**. Nach „Update Success“ noch 30 Sekunden warten.

GruClock übernimmt beim ersten Start das WLAN, das die Original-Firmware gespeichert hatte. Das Display zeigt kurz den Startbildschirm mit der IP-Adresse, meist dieselbe wie vorher. Die Uhr bleibt also in deinem WLAN:

- **IP aus deinem Heimnetz** (z. B. `192.168.0.123`): Schritt 5 und 7 überspringen, in Schritt 6 statt `192.168.4.1` diese IP verwenden.
- **`IP: 192.168.4.1`**: Die Uhr kommt nicht in dein WLAN (z. B. falsches Passwort oder 5-GHz-Netz) und hat ihr **eigenes WLAN „GeekMagic“** geöffnet. Dann weiter mit Schritt 5.

## Schritt 5: Mit dem WLAN der Uhr verbinden (nur bei `IP: 192.168.4.1`)

1. Am PC oder Handy das WLAN **`GeekMagic`** auswählen.
2. Passwort: **`$str0ngPa$$w0rd`**
3. Die Meldung „Kein Internet“ ignorieren und verbunden bleiben.

## Schritt 6: Dateisystem hochladen

1. **`http://<IP-der-Uhr>/update`** öffnen (bzw. **`http://192.168.4.1/update`**, wenn die Uhr ihr eigenes WLAN geöffnet hat). Das ist jetzt die Update-Seite von GruClock: „GruClock Update“.
2. Im unteren Bereich **Dateisystem** die Datei **`gruclock-<version>-littlefs.bin`** auswählen.
3. **Dateisystem aktualisieren** klicken.
4. Etwa **eine Minute** warten, bis „Update Success! Rebooting...“ erscheint. Dabei den Browser-Tab nicht wechseln.

> `http://192.168.4.1/` zeigt **vor** diesem Schritt nur „Not found“. Das ist normal: Das Web-Interface steckt im Dateisystem.

## Schritt 7: Heim-WLAN eintragen (nur bei `IP: 192.168.4.1`)

1. **`http://192.168.4.1/`** öffnen, es erscheint das GruClock-Web-Interface.
2. **WiFi** öffnen.
3. Unter **Connect** dein **2,4-GHz-WLAN** (SSID) und das Passwort eintragen.
4. **Save & Connect** klicken.

Die Uhr verbindet sich mit deinem WLAN und zeigt **„Connected ! IP: …“** mit ihrer neuen Adresse. Das WLAN „GeekMagic“ verschwindet, das ist normal. Das Netzwerk steht jetzt in der Liste **Gespeicherte Netzwerke**, dort kannst du später weitere hinzufügen und die Reihenfolge festlegen.

## Schritt 8: Fertig, einrichten

1. Den PC wieder mit deinem Heim-WLAN verbinden.
2. **`http://<neue-IP-der-Uhr>/`** öffnen → **Uhr & Neue Lage**.
3. Dort lassen sich einstellen: Countdown-Ziel und -Titel, welche Seiten wie lange angezeigt werden, Sekunden bzw. Sekunden-Leiste, Farben, Zeitzone (Standard: Europe/Vienna), NTP-Server. Oben siehst du im **Display-Spiegel**, was die Uhr gerade anzeigt.

Die Uhrzeit holt sich die Uhr selbst aus dem Internet (NTP). Bis dahin zeigt sie „Warte auf Uhrzeit…“.

---

## Später: GruClock aktualisieren

1. Neue Dateien aus dem [Release](../../../releases/latest) laden.
2. `http://<IP-der-Uhr>/update` öffnen.
3. Erst **Firmware**, nach dem Neustart, falls in den Release-Notes angegeben, das **Dateisystem** hochladen.

Deine Einstellungen (Countdown, Farben, Seiten, Zeitzone, WLAN-Liste) bleiben erhalten.

> **Tipp:** Während eines Uploads keine anderen Tabs mit dem Web-Interface der Uhr offen lassen. Die Uhr hat wenig Speicher, und ständige Anfragen anderer Tabs können einen großen Upload abbrechen. Die aktuellen Seiten pausieren ihre Anfragen während eines Uploads selbst.

Für Fortgeschrittene geht es auch per Kommandozeile:

```
curl -F "firmware=@gruclock-<version>-firmware.bin" http://<IP>/update
curl -F "filesystem=@gruclock-<version>-littlefs.bin" http://<IP>/update
```

---

## Probleme und Lösungen

| Problem | Lösung |
|---|---|
| `http://192.168.4.1/` zeigt „Not found“ | Das Dateisystem fehlt noch: Schritt 6 ausführen. |
| Update-Seite meldet `Update error: …` | GruClock hat die Datei abgelehnt, es wurde **nichts** aktiviert. Häufige Gründe: falsche Datei im falschen Feld (`firmware` ↔ `filesystem`), Datei unvollständig heruntergeladen oder Firmware für ein anderes Modell. Datei neu herunterladen und ins richtige Feld legen. |
| Upload bricht mitten im Dateisystem ab | Erneut hochladen. Die Update-Seite steckt in der Firmware und funktioniert auch mit kaputtem Dateisystem weiter. Andere Tabs der Uhr vorher schließen. |
| Die Uhr ist nicht mehr unter ihrer IP erreichbar | Auf dem Display steht nach jedem Start die aktuelle IP. Findet die Uhr kein bekanntes WLAN, öffnet sie nach dem Start bzw. nach einigen Minuten das WLAN `GeekMagic` (192.168.4.1). |
| Auf dem Display steht „Kein WLAN“ | Die Uhr kennt kein erreichbares WLAN: Schritt 5 und 7 wiederholen. |
| Auf dem Display steht „Warte auf Uhrzeit…“ | Die Uhr ist im WLAN, erreicht aber den Zeitserver nicht. Internetverbindung prüfen, NTP-Server unter *Uhr & Neue Lage* ändern. |
| Die Uhr startet mit einem Debug-Bildschirm und dem WLAN `GeekMagic` | Das ist der **Rettungsmodus** nach mehreren Fehlstarts: `http://192.168.4.1/update` öffnen und eine funktionierende Firmware hochladen, siehe [RECOVERY.md](RECOVERY.md). |
| Das Web-Interface sieht kaputt oder veraltet aus | Seite mit **Strg + F5** neu laden. |

Weitere Hilfe: [RECOVERY.md](RECOVERY.md).
