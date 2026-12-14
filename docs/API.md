# HTTP-API

Basis-URL: `http://<IP-der-Uhr>`. Antworten sind JSON und werden nicht gecacht.

**Anmeldung:** Standardmäßig keine. Ist der Token-Schutz eingeschaltet (siehe `/api/v1/auth`), braucht jede Anfrage den Header `Authorization: Bearer <token>`. `/update` und `/api/v1/auth` (GET) funktionieren immer ohne Token.

## Uhr, Seiten, Countdown

| Methode | Pfad | Beschreibung |
|---|---|---|
| GET | `/api/v1/clock/config` | alle Einstellungen der Uhr |
| POST | `/api/v1/clock/config` | Einstellungen ändern (beliebige Teilmenge; alle Felder werden geprüft, bei einem Fehler wird nichts übernommen) |
| GET | `/api/v1/clock/state` | aktuelle Ortszeit, Countdown-Werte, Seite, freier Speicher, Laufzeit, Neustart-Grund |
| POST | `/api/v1/clock/page` | Seite sofort anzeigen: `{"page": 0}` Uhrzeit, `1` Datum, `2` Neue Lage |
| GET | `/api/v1/display/frame` | was gerade auf dem Display steht (für den Display-Spiegel), siehe unten |

Felder von `/api/v1/clock/config`:

| Feld | Typ / Werte | Standard |
|---|---|---|
| `tz_name` | Name der Zeitzone (nur zur Anzeige) | `Europe/Vienna` |
| `timezone` | POSIX-TZ-String | `CET-1CEST,M3.5.0,M10.5.0/3` |
| `ntp_server`, `ntp_server2` | Hostnamen | `at.pool.ntp.org`, `pool.ntp.org` |
| `pages` | Bitmaske aktiver Seiten (1 Uhrzeit, 2 Datum, 4 Neue Lage) | `7` |
| `page_durations` | `[Uhrzeit, Datum, Neue Lage]` in Sekunden, je 3–3600. Die Rotation richtet sich nach der Uhrzeit: der Zyklus der aktiven Seiten beginnt um 0:00:00 Ortszeit, Uhren mit gleichen Einstellungen wechseln also gleichzeitig, egal wann sie gestartet wurden | `[10, 10, 10]` |
| `clock_show_seconds` | Sekunden auf der Uhrzeit-Seite | `true` |
| `clock_blink_colon` | Doppelpunkt blinkt | `false` |
| `clock_seconds_bar` | Sekunden-Leiste am Rand (nur wenn Sekunden ausgeblendet) | `true` |
| `colors` | 3 × `{"mode": 0\|1\|2, "color": "#RRGGBB"}`: 0 fest, 1 Verlauf über die Sekunden, 2 rotierend | weiß, fest |
| `color_rotate_seconds` | Dauer einer Farbrunde bei „rotierend“, 2–3600 | `60` |
| `countdown_target` | Ortszeit `YYYY-MM-DDTHH:MM` oder `""` | `""` |
| `countdown_title` | max. 24 Byte (Umlaute erlaubt) | `Neue Lage` |

Beispiel:

```
curl -X POST -H "Content-Type: application/json" \
     -d '{"countdown_target":"2026-12-31T18:00","colors":[{"mode":1,"color":"#FFFFFF"},{"mode":0,"color":"#00FF7F"},{"mode":2,"color":"#FFFFFF"}]}' \
     http://<IP>/api/v1/clock/config
```

**Arbeitstage** zählen Montag bis Freitag, von morgen bis einschließlich Zieltag, ohne Feiertage. **Tage, Stunden, Minuten** sind volle Einheiten bis zum Zielzeitpunkt.

### Format von `/api/v1/display/frame`

```
{"screen":"page|info|other","page":0,"party":false,"els":[...]}
```

| Element | Bedeutung |
|---|---|
| `["r",x,y,w,h,radius,rgb565]` | gefülltes (abgerundetes) Rechteck |
| `["d",x,y,w,h,dicke,ziffer,rgb565]` | 7-Segment-Ziffer |
| `["t",x,y,size,rgb565,[cp437-bytes]]` | Text in der eingebauten 6×8-Schrift (Größe = Faktor), schwarzer Hintergrund |

`screen: "other"` bedeutet: Startbild, GIF oder eine Meldung, deren Inhalt nicht gespiegelt wird.

## WLAN

| Methode | Pfad | Beschreibung |
|---|---|---|
| GET | `/api/v1/wifi/networks` | gespeicherte Netzwerke in Prioritätsreihenfolge (ohne Passwörter) |
| POST | `/api/v1/wifi/networks` | Liste ersetzen: `{"networks":[{"ssid":"A","password":"…"},{"ssid":"B"}]}`. Ohne `password` bleibt das gespeicherte erhalten; max. 5 Einträge, Passwort leer oder 8–63 Zeichen |
| POST | `/api/v1/wifi/connect` | sofort verbinden: `{"ssid":"…","password":"…"}`; bei Erfolg kommt das Netz oben in die Liste |
| GET | `/api/v1/wifi/status` | verbunden?, SSID, IP |
| GET | `/api/v1/wifi/scan` | sichtbare Netzwerke |

## Call-Home

Die Uhr meldet sich bei einem Portal ([GruClock-Web](https://github.com/cpfaffinger/GruClock-Web)). Standard: `http://gruclock-admin.gleesh.net`; eine gespeicherte Adresse des früheren Portals `gruclock.ogb.net` wird beim Start darauf umgestellt. `{"url":""}` schaltet die Meldungen aus.

| Methode | Pfad | Beschreibung |
|---|---|---|
| GET | `/api/v1/callhome` | Status: URL, Geräte-ID, letzte Meldung, Fehler, wartende Log-Zeilen, Fernkonfiguration (Schlüssel vorhanden, letzte Revision, Ergebnis) |
| POST | `/api/v1/callhome` | Portal setzen: `{"url":"http://gruclock-admin.gleesh.net"}`, `{"url":""}` schaltet aus. Eine neue Adresse löscht den Schlüssel für Fernkonfiguration |
| GET | `/api/v1/locate` | Locate-Status: `{"active":bool,"remaining_s":n,"source":"local\|portal"}` |
| POST | `/api/v1/locate` | Uhr „finden“ wie die UID-Leuchte am Server: `{"seconds":300}` zeigt so lange einen blau pulsierenden Rahmen, Sonar-Ringe, „HIER BIN ICH“, Geräte-ID und IP (Standard 300, höchstens 3600); `{"seconds":0}` beendet |

Die Uhr schickt jede Minute (bei Warnungen oder Fehlern im Log nach 15 s; das Portal gibt beide Werte in jeder Antwort vor) `POST <url>/api/v1/device/checkin` mit Geräte-ID (`gc-` + Chip-ID), einem zufälligen Geräteschlüssel (das Portal bindet ihn bei der ersten Meldung an die ID), Firmware, IP, WLAN-Name und Signal, Laufzeit, Speicher, Neustart-Grund, den Einstellungen **ohne** WLAN-Passwörter und API-Token und den neuen Log-Zeilen.

**Fernkonfiguration:** Das Portal kann die Uhr-Einstellungen ändern (die Felder von `POST /api/v1/clock/config`), nie WLAN, API-Token oder Portal-Adresse. Die Änderung kommt mit der Antwort auf eine Meldung, signiert mit HMAC-SHA256 unter einem Schlüssel, den die Uhr einmal vom Portal bekommt (*trust on first use*), und mit einer Revision, die höher sein muss als die zuletzt übernommene. Die Uhr prüft die Werte wie bei einer lokalen Änderung und meldet das Ergebnis nach 3 s. Wird die Portal-Adresse geändert, löscht die Uhr den Schlüssel.

**Locate aus dem Portal:** Die Antwort auf eine Meldung kann den Locate-Bildschirm ein- oder ausschalten (`locate_s`, Sekunden, 0 = aus). Das ist nicht signiert, es ändert nur die Anzeige, höchstens eine Stunde lang. Ein an der Uhr selbst gestartetes Locate beendet das Portal nicht. Solange die Uhr leuchtet, meldet sie sich alle 10 s.

Die Verbindung ist **HTTP**: Eine TLS-Bibliothek (BearSSL) macht die Firmware ~115 KB größer, dann passt kein Update über WLAN mehr neben die laufende Firmware (1 MB Programmbereich). Wer per USB flasht, kann mit `-DCALLHOME_TLS=1` bauen und `https://` verwenden.

## System

| Methode | Pfad | Beschreibung |
|---|---|---|
| GET | `/api/v1/logs` | die letzten 40 Systemmeldungen (RAM) |
| GET | `/api/v1/logs/download` | Log als Textdatei |
| POST | `/api/v1/logs/clear` | Log leeren |
| POST | `/api/v1/reboot` | Neustart |
| GET / POST | `/api/v1/ntp/config` | primären NTP-Server lesen / setzen |
| GET | `/api/v1/ntp/status` | letzter Zeitabgleich |
| POST | `/api/v1/ntp/sync` | Zeitabgleich sofort |
| GET / POST | `/api/v1/display/rotation` | Display-Drehung |
| GET | `/api/v1/auth` | `{"enabled":bool,"token_set":bool}` |
| POST | `/api/v1/auth` | Token-Schutz ein/aus: `{"enabled":true}` (zum Einschalten muss ein Token gesetzt sein und im Header mitgeschickt werden) |
| GET | `/api/v1/token/check` | Token prüfen |
| POST | `/api/v1/token/save` | Token setzen: `{"token":"…"}` (1–64 Zeichen) |

## Updates

| Methode | Pfad | Beschreibung |
|---|---|---|
| GET / POST | `/update` | Update-Seite; Formularfelder `firmware` bzw. `filesystem` (multipart). Immer ohne Login. |
| POST | `/api/v1/ota/fw`, `/api/v1/ota/fs` | Upload über die API (vom Web-Interface benutzt) |
| GET | `/api/v1/ota/status` | Fortschritt |
| POST | `/api/v1/ota/cancel` | abbrechen |

Alle Upload-Wege prüfen die Datei (siehe README, „Sicherheit beim Flashen“). Abgelehnte Dateien werden mit `Update error: <Grund>` (HTTP 400) beantwortet.

## GIFs (vom Upstream-Projekt)

| Methode | Pfad | Beschreibung |
|---|---|---|
| GET | `/api/v1/gif` | GIF-Liste |
| POST | `/api/v1/gif` | GIF hochladen (multipart) |
| POST | `/api/v1/gif/play`, `/api/v1/gif/stop` | abspielen / stoppen |
| DELETE | `/api/v1/gif` | löschen |

> Hinweis: Der GIF-Decoder braucht etwa 23 KB zusammenhängenden Speicher. Mit allen GruClock-Funktionen sind meist nur ~15 KB frei, die Wiedergabe startet dann nicht (ohne Absturz).

## Rettungsmodus

Im Rettungsmodus (WLAN `GeekMagic`, `http://192.168.4.1`) gibt es nur `/update` sowie `/api/v1/rescue/status`, `/api/v1/rescue/ota`, `/api/v1/rescue/token`, `/api/v1/rescue/reboot` und `/api/v1/rescue/reset`.
