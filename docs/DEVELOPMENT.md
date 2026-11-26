# Entwicklung

## Bauen

Voraussetzung: [PlatformIO Core](https://platformio.org/install/cli) (`pip install platformio`).

```
pio run                 # Firmware  -> .pio/build/esp12e/firmware.bin
pio run -t buildfs      # Dateisystem aus data/ -> .pio/build/esp12e/littlefs.bin
pio check --fail-on-defect high   # statische Analyse (clang-tidy), wie in der CI
```

Die Versionsnummer kommt aus `git describe` (`scripts/git_version.py`). Ein Release-Tag wie `gruclock-v1.0.0` wird damit direkt zur Version auf der Update-Seite.

## Speicheraufteilung (wichtig)

`eagle.flash.4m3m.ld`, **identisch zur Original-Firmware**:

| Bereich | Adresse |
|---|---|
| Bootloader + Programm | `0x000000` – `0x0FFFFF` (Programm max. ~1 MB, Update-Puffer dahinter) |
| LittleFS (8192-Byte-Blöcke, 381 Blöcke) | `0x100000` – `0x3F9FFF` (3.121.152 Bytes) |
| EEPROM (SecureStorage: WLAN-Liste, Token) | `0x3FB000` |

Nur mit dieser Aufteilung lässt sich zwischen Original-Firmware und GruClock hin- und herflashen, ohne das Dateisystem zu zerstören.

Das EEPROM ist ein einziger Flash-Sektor, der bei jedem Schreiben gelöscht und neu beschrieben wird. Fällt dabei der Strom aus, ist der Inhalt weg. Deshalb:

- Der EEPROM-Inhalt wird nur geschrieben, wenn sich WLAN-Liste oder Token wirklich ändern, nicht beim Start.
- Der Boot-Zähler für den Rettungsmodus liegt in LittleFS (`/bootcount`), nicht im EEPROM.
- Eine verschleierte Kopie des EEPROM-Inhalts liegt in LittleFS (`/nvs.bak`, wird nicht ausgeliefert). Ist das EEPROM beim Start unlesbar, stellt die Firmware WLAN-Liste und Token daraus wieder her. Nach einem Dateisystem-Update wird die Kopie neu angelegt.

## Bild-Kennung (sonst lehnt `/update` die eigene Firmware ab)

Die Update-Prüfung (`src/boot/ImageCheck.cpp`) nimmt nur Firmware an, die die Kennung
`GRUCLOCK-IMAGE:SmallTV-Ultra:ESP8266:4M3M` enthält (oder die Original-SmallTV-Ultra-Firmware). Jeder Build dieses
Repositories enthält sie automatisch. Wer Firmware aus anderem Code einspielen will (z. B. ein Upstream-Build), muss
diese Zeichenkette dort einbauen **und** dafür sorgen, dass der Linker sie nicht entfernt (sie muss im Code benutzt
werden, z. B. einmal per `Serial.println` ausgeben).

## Tests

Reine Logik (Kalender, Arbeitstage, Countdown, Zeitzone, Farben, Sekunden-Leiste, Bildprüfung) ist ohne Hardware
getestet:

```
tools/run_host_tests.sh
```

- Linux/macOS: braucht einen C++17-Compiler.
- Windows (Git Bash): `pip install ziglang` und WSL. Die Tests werden für Linux gebaut und in WSL ausgeführt, damit die POSIX-Zeitzonen-Regeln wie auf dem Gerät gelten.
- Die Bildprüfungs-Tests laufen gegen die echten Images: den eigenen Build und die offizielle GeekMagic-Firmware V9.0.50, die automatisch vom Hersteller-Repository geladen wird.

Web-Interface ohne Gerät testen:

```
python tools/mock_device.py      # http://localhost:8765/  (bildet die API nach)
```

Vorschaubilder der Seiten für die Doku: `python tools/render_preview.py` (braucht `pip install pillow`).

## Aufbau

| Pfad | Inhalt |
|---|---|
| `src/clock/ClockPages.cpp` | die drei Seiten, Party-Animation, Sekunden-Leiste, Export für den Display-Spiegel |
| `src/clock/TimeMath.cpp` | Kalender, Arbeitstage, Countdown, Umlaute (rein, getestet) |
| `src/clock/ColorMath.cpp` | Farbmodi (rein, getestet) |
| `src/clock/PerimeterBar.cpp` | Geometrie der Sekunden-Leiste (rein, getestet) |
| `src/boot/ImageCheck.cpp` | Prüfung hochgeladener Images (rein, getestet) |
| `src/boot/SafeUpdate.cpp` | einziger Schreibweg für alle Uploads, Update-Seite `/update` |
| `src/boot/RescueMode.cpp` | Boot-Loop-Erkennung und Rettungsmodus |
| `src/web/GruApi.cpp` | GruClock-API (Uhr, Spiegel, WLAN-Liste, Token-Schalter) |
| `src/ntp/NTPClient.cpp` | SNTP im Hintergrund mit POSIX-Zeitzone |
| `src/wireless/WiFiManager.cpp` | WLAN-Liste mit Priorität, Neuverbindung, Fallback auf eigenes WLAN |
| `data/web/` | Web-Interface (Alpine.js + Pico CSS) |
| `data/config.json` | neutrale Standard-Konfiguration (ohne Geheimnisse) im Dateisystem-Image |
| `test/host/` | Host-Unit-Tests |
| `tools/` | Tests, Mock-Gerät, Backup der Original-Firmware, Vorschaubilder |

## Release erstellen

1. Tag setzen: `git tag gruclock-vX.Y.Z`
2. `pio run && pio run -t buildfs`, Tests laufen lassen
3. `firmware.bin` und `littlefs.bin` als `gruclock-vX.Y.Z-firmware.bin` / `-littlefs.bin` mit `SHA256SUMS.txt` als Release hochladen
