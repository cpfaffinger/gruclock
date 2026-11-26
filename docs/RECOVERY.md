# Rettung, Rückweg und Notfall

## 1. Rettungsmodus (automatisch)

Stürzt die Firmware **dreimal hintereinander** ab, bevor sie stabil läuft, startet die Uhr beim nächsten Mal im **Rettungsmodus**. Als stabil gilt sie, sobald jede aktive Seite einmal gezeichnet wurde, spätestens nach 15 Minuten.

- Das Display zeigt einen Debug-Bildschirm.
- Die Uhr öffnet das WLAN **`GeekMagic`**, Passwort **`$str0ngPa$$w0rd`**.
- Unter **`http://192.168.4.1/update`** lässt sich eine funktionierende Firmware und bei Bedarf ein Dateisystem hochladen, etwa die vorherige Version aus den [Releases](../../../releases).
- Nach dem Update startet die Uhr normal.

> Auch dreimal schnell hintereinander den Stecker ziehen (jeweils bevor alle Seiten einmal angezeigt wurden) führt in den Rettungsmodus. Ein normaler Neustart beendet ihn wieder.
>
> Ist 10 Minuten lang niemand mit dem WLAN `GeekMagic` verbunden, startet die Uhr von selbst normal neu. So bleibt sie nach Stromschwankungen in der Nacht nicht im Rettungsmodus hängen. Liegt wirklich ein Absturz vor, landet sie nach drei Fehlstarts wieder hier.

## 2. Zu einer älteren GruClock-Version zurück

Jede Version aus den [Releases](../../../releases) lässt sich über `http://<IP>/update` einspielen: erst Firmware, dann Dateisystem. Die Einstellungen bleiben erhalten.

## 3. Zurück zur Original-Firmware von GeekMagic

> ⚠️ Dieser Weg ist dokumentiert und alle Bausteine wurden einzeln geprüft: Die GruClock-Update-Seite nimmt die Original-Firmware und Original-Dateisysteme an. Der **komplette Rückweg wurde aber noch nicht an einem Gerät durchgespielt.**

Die Original-Firmware braucht neben dem Programm auch ihr **eigenes Dateisystem** (Schriften, Wetter-Icons, Web-Seiten). Darum zuerst das Dateisystem, dann die Firmware:

### a) Mit eigenem Backup (empfohlen)

Voraussetzung: Du hast vor der Installation `tools/backup_stock.py` ausgeführt (siehe [FLASHING.md](FLASHING.md), Schritt 3).

1. Aus dem Backup-Ordner ein Dateisystem-Abbild bauen. `mklittlefs` wird mit [PlatformIO](https://platformio.org/) installiert, unter Windows liegt es in `%USERPROFILE%\.platformio\packages\tool-mklittlefs\`:
   ```
   mklittlefs -c stock-backup-<ip>/files -b 8192 -p 256 -s 3121152 stock-restore-littlefs.bin
   ```
2. `http://<IP>/update` → **Dateisystem** → `stock-restore-littlefs.bin`
3. `http://<IP>/update` → **Firmware** → Original-Firmware, z. B. `FW-Smalltv-Ultra-V9.0.50.bin` aus [GeekMagicClock/smalltv-ultra](https://github.com/GeekMagicClock/smalltv-ultra) (das ZIP entpacken)
4. Die Uhr startet mit der Original-Firmware. Das WLAN-Passwort war im Backup maskiert, deshalb musst du das WLAN wie bei einer neuen Uhr laut GeekMagic-Anleitung neu einrichten. Danach kannst du dort auf die neueste Original-Version aktualisieren.

### b) Ohne eigenes Backup

Im Repository liegt das Vollabbild eines SmallTV-Ultra mit Original-Firmware V9.0.40 (`backup/Smalltv-Ultra/9.0.40_backup_full.bin`, aus dem Upstream-Projekt). Daraus lässt sich das Dateisystem ausschneiden:

```
python -c "d=open('backup/Smalltv-Ultra/9.0.40_backup_full.bin','rb').read(); open('stock-fs-9.0.40.bin','wb').write(d[0x100000:0x3FA000])"
```

Danach wie oben ab Schritt 2, mit `stock-fs-9.0.40.bin` als Dateisystem.

## 4. Notfall: USB-Seriell-Adapter (wenn gar nichts mehr geht)

Startet die Uhr gar nicht mehr, zum Beispiel nach einem Stromausfall in den Sekunden direkt nach einem Update, hilft nur der serielle Anschluss.

**Material:** USB-Seriell-Adapter mit **3,3 V** (z. B. CP2102 oder CH340, ca. 3 €), ein paar Kabel, [esptool](https://github.com/espressif/esptool) (`pip install esptool`).

1. Die zwei Schrauben unten lösen und das Gehäuse nach hinten aufschieben.
2. Den Adapter an die Lötpunkte TX, RX, GND und 3V3 anschließen. Pinbelegung: siehe [Bild](../.github/assets/03-pinout.jpg) aus dem Upstream-Projekt. TX des Adapters geht an RX der Uhr und umgekehrt.
3. **GPIO0 beim Einschalten mit GND verbinden**. Dadurch startet die Uhr im Flash-Modus.
4. Optional zuerst den kompletten Speicher sichern:
   ```
   python -m esptool --chip esp8266 --port COM5 --baud 115200 read_flash 0 0x400000 backup-full.bin
   ```
5. GruClock einspielen (Firmware an 0x0, Dateisystem an 0x100000):
   ```
   python -m esptool --chip esp8266 --port COM5 write_flash 0x0 gruclock-<version>-firmware.bin 0x100000 gruclock-<version>-littlefs.bin
   ```
   Für die Original-Firmware nimmst du deren `.bin` an `0x0` und ein Original-Dateisystem an `0x100000`.

`COM5` durch den Port des Adapters ersetzen (Windows: Geräte-Manager, Linux: `/dev/ttyUSB0`).
