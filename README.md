# GruClock

**Offene Firmware für den GeekMagic SmallTV-Ultra:** Uhrzeit, Datum und ein „Neue Lage“-Countdown mit Party-Animation, Farben, WLAN-Liste und abgesicherte Updates über WLAN, ohne Löten und ohne USB-Adapter.

> **English:** GruClock is an open firmware for the **GeekMagic SmallTV-Ultra** (ESP8266, 4 MB). It shows a 7-segment clock, the date and a countdown (days, workdays, hours, minutes, H:MM:SS, party animation when reached), with per-page colors and durations, a live display mirror in the web UI, a prioritised Wi-Fi list and validated over-the-air updates. It is installed from the original firmware's own update page, no soldering needed. Step-by-step guide (German): [docs/FLASHING.md](docs/FLASHING.md). Based on [Times-Z/GeekMagic-Open-Firmware](https://github.com/Times-Z/GeekMagic-Open-Firmware), GPL-3.0.

| Uhrzeit | Uhrzeit mit Sekunden-Leiste | Datum | Neue Lage |
|:---:|:---:|:---:|:---:|
| ![Uhrzeit](docs/images/page-clock.png) | ![Sekundenleiste](docs/images/page-clock-bar.png) | ![Datum](docs/images/page-date.png) | ![Countdown](docs/images/page-countdown.png) |

<sub>Die Bilder sind mit `tools/render_preview.py` aus derselben Geometrie und Schrift erzeugt, die die Firmware verwendet.</sub>

---

## Funktionen

- **Drei Seiten, die automatisch wechseln** (Dauer pro Seite einstellbar, einzelne Seiten abschaltbar)
  - **Uhrzeit:** große 7-Segment-Ziffern; Sekunden ein- oder ausblendbar, blinkender Doppelpunkt, bei ausgeblendeten Sekunden eine **Sekunden-Leiste**, die in einer Minute einmal um den Bildschirmrand läuft
  - **Datum:** Wochentag, Tag, Monat, Jahr (deutsch)
  - **Neue Lage:** Countdown bis zu einem Datum deiner Wahl: Tage, Arbeitstage (Mo–Fr), Stunden, Minuten und HH:MM:SS. Ist das Ziel erreicht, gibt es eine **Party-Animation**.
- **Farben pro Seite:** feste Farbe, Farbverlauf über die Sekunden oder rotierende Farbe
- **Display-Spiegel** im Web-Interface: zeigt live, was die Uhr gerade anzeigt
- **Zeit:** Zeitzone Europe/Vienna voreingestellt (änderbar), NTP `at.pool.ntp.org` + `pool.ntp.org`, Sommer-/Winterzeit automatisch
- **WLAN-Liste:** bis zu 5 Netzwerke mit Priorität; verliert die Uhr das WLAN, verbindet sie sich neu oder öffnet ihr eigenes WLAN
- **Sichere Updates:** jede hochgeladene Datei wird geprüft, bevor sie aktiviert wird; Rettungsmodus bei Abstürzen; Einstellungen bleiben bei Updates erhalten
- **System-Log** der letzten 40 Meldungen im Web-Interface
- **Call-Home:** die Uhr meldet Status, Einstellungen (ohne Passwörter) und ihr Log an ein Portal wie [GruClock-Web](https://github.com/cpfaffinger/GruClock-Web), so behältst du mehrere Uhren im Blick. Ab Werk `http://gruclock-admin.gleesh.net`, unter **Call-Home** änderbar oder abschaltbar. Das Portal kann die Uhr-Einstellungen ändern und die Uhr **finden** lassen: wie die UID-Leuchte an einem Server zeigt sie dann einen blau pulsierenden Rahmen mit Sonar-Ringen, „HIER BIN ICH“, Geräte-ID und IP (auch lokal: `POST /api/v1/locate`)

## Passt das auf mein Gerät?

Nur für den **GeekMagic SmallTV-Ultra** (weißes oder farbiges Würfelgehäuse, ESP8266, beim Start steht `Ultra-V9.x.xx` auf dem Display).

| Gerät | Geeignet |
|---|---|
| SmallTV-**Ultra** (Original-Firmware `Ultra-V9.x`) | ✅ ja |
| SmallTV-**Pro** (ESP32) | ❌ nein |
| HelloCubic / andere Modelle | ❌ nein |

Die Update-Seite der GruClock lehnt Firmware für andere Modelle ab. Die Original-Firmware von GeekMagic prüft das nicht. Prüfe das Modell deshalb **vor** dem ersten Flashen.

## Installation in Kurzform

Die ausführliche Anleitung für Einsteiger mit allen Schritten und Problemlösungen steht in **[docs/FLASHING.md](docs/FLASHING.md)**.

1. Die beiden Dateien aus dem neuesten [Release](../../releases/latest) herunterladen: `gruclock-…-firmware.bin` und `gruclock-…-littlefs.bin`
2. Im Browser `http://<IP-der-Uhr>/update` öffnen (die Update-Seite der Original-Firmware) → **Firmware** → `…-firmware.bin` → *Update*
3. Die Uhr übernimmt das WLAN der Original-Firmware und zeigt beim Start ihre IP. `http://<IP-der-Uhr>/update` öffnen → **Dateisystem** → `…-littlefs.bin` → fertig
4. Nur falls auf dem Display `IP: 192.168.4.1` steht (WLAN nicht erreichbar): mit dem WLAN **`GeekMagic`** verbinden (Passwort `$str0ngPa$$w0rd`), Schritt 3 mit `http://192.168.4.1/update` ausführen, dann `http://192.168.4.1/` → **WiFi** → dein Heim-WLAN (2,4 GHz) eintragen

## Zugangsdaten (alle bewusst öffentlich)

GruClock hat **keine geheimen Zugangsdaten**. Diese Werte gelten für jedes Gerät:

| Was | Wert |
|---|---|
| WLAN der Uhr (wenn sie kein Heim-WLAN findet) | SSID **`GeekMagic`**, Passwort **`$str0ngPa$$w0rd`** |
| Adresse im WLAN der Uhr | **`http://192.168.4.1`** |
| Update-Seite | `http://<IP>/update`, **ohne Login** |
| Web-Interface und API | **ohne Login**, der API-Token-Schutz ist standardmäßig **aus** |
| API-Token | wird nicht gebraucht; wer möchte, setzt auf der Seite *API Token* einen eigenen und schaltet den Schutz ein |

> Die Uhr ist damit für jeden in deinem WLAN bedienbar. Für eine Uhr im Heimnetz ist das gewollt. Wer das nicht möchte, schaltet auf der Seite *API Token* den Token-Schutz ein.

## Web-Interface

Erreichbar unter `http://<IP-der-Uhr>/`. Die IP steht nach jedem Start einige Sekunden auf dem Display.

| Seite | Inhalt |
|---|---|
| **Uhr & Neue Lage** | Display-Spiegel, Countdown-Ziel und -Titel, Seiten und Anzeigedauer, Sekunden/Doppelpunkt/Sekunden-Leiste, Farben, Zeitzone, NTP |
| **WiFi** | gespeicherte Netzwerke (Reihenfolge = Priorität), Netzwerksuche, sofort verbinden |
| **Firmware / FS Update** | Updates hochladen (alternativ `http://<IP>/update`) |
| **API Token** | optionalen Token-Schutz ein- und ausschalten |
| **Logs** | die letzten 40 Systemmeldungen, automatisch aktualisiert |
| **Call-Home** | Portal-Adresse setzen (leer = aus), Status der letzten Meldung |

Die API ist in [docs/API.md](docs/API.md) beschrieben.

## Sicherheit beim Flashen

- **Dateiprüfung:** Jede Datei, die über `/update`, die API oder den Rettungsmodus hochgeladen wird, muss eine GruClock-Firmware, die Original-Firmware des SmallTV-Ultra oder ein Dateisystem mit exakt passendem Speicherlayout sein. Abgeschnittene, verlängerte oder fremde Dateien werden abgelehnt, bevor etwas aktiviert wird. Ein Dateisystem prüft die Uhr schon am ersten Datenblock, also bevor sie überhaupt etwas schreibt.
- **Rettungsmodus:** Stürzt die Firmware dreimal hintereinander beim Start ab, öffnet die Uhr das WLAN `GeekMagic` mit der Update-Seite unter `http://192.168.4.1/update`.
- **Einstellungen bleiben erhalten**, auch bei Dateisystem-Updates.
- **Ein Restrisiko bleibt**, denn der ESP8266 kann nicht mit zwei Firmware-Kopien arbeiten (kein A/B). Fällt der Strom in den wenigen Sekunden nach einem Update aus, oder startet eine Firmware gar nicht, hilft nur ein USB-Seriell-Adapter (3,3 V, ca. 3 €). Siehe [docs/RECOVERY.md](docs/RECOVERY.md).

**Nutzung auf eigene Gefahr.** Das Flashen fremder Firmware kann das Gerät unbrauchbar machen und erlischt eventuell die Gewährleistung.

## Dokumentation

| Dokument | Inhalt |
|---|---|
| [docs/FLASHING.md](docs/FLASHING.md) | Schritt-für-Schritt-Installation von der Original-Firmware aus, Updates, Problemlösungen |
| [docs/RECOVERY.md](docs/RECOVERY.md) | Rettungsmodus, Rückweg zur Original-Firmware, Notfall per USB-Seriell-Adapter |
| [docs/API.md](docs/API.md) | HTTP-API (Uhr, Countdown, Display-Spiegel, WLAN, Logs) |
| [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) | Bauen mit PlatformIO, Tests, Projektaufbau |
| [docs/open-firmware-upstream.md](docs/open-firmware-upstream.md) | Original-README der GeekMagic Open Firmware |

## Herkunft und Lizenz

GruClock baut auf der [GeekMagic Open Firmware](https://github.com/Times-Z/GeekMagic-Open-Firmware) von Times-Z auf, deren Git-Historie in diesem Repository enthalten ist. Lizenz: **GPL-3.0** (siehe [LICENSE](LICENSE)).
GeekMagic ist eine Marke ihres Inhabers. Dieses Projekt ist nicht mit GeekMagic verbunden. Die Original-Firmware gibt es beim Hersteller: [GeekMagicClock/smalltv-ultra](https://github.com/GeekMagicClock/smalltv-ultra).
