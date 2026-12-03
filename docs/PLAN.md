# Verbindlicher Umstellungsplan: nativer WAV-Touchplayer

## Ziel und Grenzen

Raspberry Pi 3B, Raspberry Pi OS (Debian 12/13), 800 × 480 Pixel im Querformat, lokaler USB-Datenträger, noch unbekannte Soundkarte. C++17, Qt ab 6.4, libmpv ab Player-Version 0.35 (Client-API 2.0), libgpiod 1.6 oder 2.x und ICU. Chromium, Node und Python werden zur Laufzeit ersetzt. Python wird ausschließlich für Installation und Diagnoseexport verwendet.

Start im vorhandenen Desktop; dessen Rotation und Touchkalibrierung bleiben bestehen. Kein ungeprüfter Wechsel zu direktem DRM/KMS-Betrieb. Keine parallele Browserengine: Rückkehr erfolgt durch Wiederherstellung eines vollständigen früheren Releases.

Der ausgewählte Titel wird in libmpv pausiert vorbereitet. Während der Player nach einer Titelauswahl auf Play wartet, lädt er bis zu drei Nachbarn ins RAM, sofern sie ins Budget passen. Das gilt auch für die automatische Auswahl des Folgetitels am Songende. Der GPIO-Druck eines bereiten Titels gibt die Wiedergabe frei und beendet laufendes Nachladen. Eine manuelle Pause löst keine Cache-Aktualisierung aus.

Dieses Dokument beschreibt Anforderungen. Es behauptet weder bereits bestandene Hardwaretests noch absolute Fehlerfreiheit. Die schriftliche Geräteabnahme in `ACCEPTANCE.md` ist vor einem Auftritt erforderlich.

## Die 20 kritischsten Funktionen und ihre Nachweise

| ID | Bestehende Funktion und verbindliches Soll | Automatischer Nachweis / zusätzlich erforderliche Geräteprüfung |
|---|---|---|
| F01 | Rahmenloses Vollbild beim Start. Touchoberfläche mit drei Karten ab der linken oberen Ecke mit 800 × 480, bei Platzmangel proportional verkleinert | `QmlTest::F01_kioskFullscreen` und `QmlTest::F01_F16_geometryAndRendering`. Referenzvergleich am Pi offen |
| F02 | Stammordner über Systemdialog wählen; Abbrechen ändert laufende Wiedergabe nicht | `PlayerTest::F02_F07_F08_F11_F12_F13_F14_F15_F18_playbackContract`; tatsächlichen Systemdialog am Pi bedienen |
| F03 | Unterordner pro Ebene anzeigen, in einen Ordner einsteigen und mit ↑ bis zum Stammordner zurückgehen. Pfadzeile und asynchrone Verzeichnisabfrage | Bibliotheks- und Controller-Tests zur Ordnernavigation, QML-Pointertest |
| F04 | Nur WAVs direkt aus ausgewähltem Ordner, `.wav`/`.WAV`, keine rekursive Playlist | `CoreTest::F03_F04_libraryIsolationAndUnicode` |
| F05 | Führende Zahlen vor Buchstaben, Zahlenteile numerisch, stabile Gleichstände und führende Nullen | `CoreTest::F05_naturalSort`; tatsächliche Bibliothek am Pi vergleichen |
| F06 | Dateiname anzeigen, vollständigen Pfad bereitstellen; gleiche Namen getrennt identifizieren | `CoreTest::F06_displayName`; Pfadinformation im nativen Tooltip |
| F07 | Titelwahl, auch derselbe Titel, stoppt und bereitet bei null vor; kein Autoplay | Player-Vertragstest und `F07_F19_staleEventsAndErrors` |
| F08 | Bildschirm-Play/Pause setzt an gleicher Stelle fort; Symbol entspricht Zustand | Player-Vertragstest und `QmlTest::F08_F09_F13_F14_pointerActions` |
| F09 | BCM 27, Pull-up, Low aktiv, 12 ms Entprellung, eine Aktion pro Betätigung, GPIO-Status | `CoreTest::F09_debounce`, Pointer-/Simulationstest. 40 Starts und 20 Fortsetzungen am Pi, p95 ≤ 100 ms, kein Start über 200 ms bei bereit gemeldeten Titeln |
| F10 | Aktuelle Zeit und Dauer als mm:ss, abgerundet, ungültig 00:00, Minuten über 59 | `CoreTest::F10_times` |
| F11 | Seek 0–100 %, Auflösung 0,1 Prozentpunkte, Pause/Playing erhalten | Player-Vertragstest; Slider per Finger prüfen |
| F12 | Startpegel 75 %, Schritte 1 %, linearer Pegel. Skala 0–100 mit Beschriftung je 25 und Strichen je 5 Prozentpunkte, aktuelle Prozentanzeige | `CoreTest::F12_volume`, QML-Pointertest, Audio-Ausgabemessung. Anlagenpegel am Pi vergleichen |
| F13 | Vorheriger Titel, bei erstem zum letzten, bei null pausiert vorbereiten | Player-Vertragstest und Pointertest |
| F14 | Nächster Titel, bei letztem zum ersten, bei null pausiert vorbereiten | Player-Vertragstest und Pointertest |
| F15 | Reguläres EOF wählt genau einmal den nächsten Titel, ohne Autoplay | Player-Vertragstest und echte libmpv-EOF-Tests |
| F16 | Lange Titel: normal, kleiner, dann 20-Sekunden-Laufschrift; Listen mit Textkürzung | QML-Bildtest; Schrift-/Symbolvergleich am Pi |
| F17 | Getrenntes Touchscrollen, aktueller Titel sichtbar, beim Zurückgehen gerade verlassener Unterordner sichtbar. Playlist-Umlauf passend nach oben oder unten | QML-Verhalten und Geräteprüfung für Wischen und Listenauswahl |
| F18 | Vorbereitung im Hintergrund mit Statuszeile und verfügbarer Titelnavigation. Start und Seek erst ab Bereitschaft, frühe Starts werden verworfen | Player-Vertragstest, Pointertest, Audioformat-/Cachetests, p95 ≤ 300 ms von Songende bis bereit bei gecachtem Folgetitel |
| F19 | Ordner-, Lade-, Audiofehler; geordnete Meldungen, Schließen/Escape, lesbare Dialoge | Player-Fehlertest, QML-Test mit langem Text und Escape |
| F20 | Bestehende Desktop-Einstiege ohne Argumente, Git-Update, Erststart mit Paketprüfung, offline nutzbarer Normalstart und rückkehrbare Vorgängerversion | `PlayerTest::F20_shutdown`, `scripts/test_update.py`; Desktopziele und Rollback am Pi prüfen |

## Zehn priorisierte Umstellungsrisiken

Die Reihenfolge ist eine Einschätzung für dieses Projekt, keine empirische Häufigkeitsstatistik.

| ID | Typischer Fehler / konkretes Risiko | Verbindliche Absicherung, Begründung und Nachweis |
|---|---|---|
| R01 | TypeScript/Python → C++: Ganzzahldivision, Zeit-Einheiten, UTF-8, Objektlebenszeit oder Sprache falsch | Gleitkommawerte für Seek/Gain, Sekunden ausdrücklich benennen, Unicode intern als QString, UTF-8 an Dateigrenzen, unveränderte Pfade, RAII. Bestandsbeschriftungen einschließlich Volume erhalten; neue Status-/Fehlertexte deutsch. Tests mit ä/ö/ß, Unicode, Sonderzeichen, 0,1-%-Seek und 75-%-Pegel. Sanitizer prüft Speicherfehler. Explizite Typen/Konvertierungen vermeiden stillschweigende Übersetzungsfehler. |
| R02 | DPI, Systemtheme, Fonts oder CSS-rem falsch übertragen | Feste 800×480-Gestaltung mit eigenem Basic-Stil; fraktionale CSS-Schriftgrößen über DPI-bezogene Punktgrößen statt Abrunden erhalten. CSS-Alpha-Farben ausdrücklich in Qt-ARGB umrechnen und testen. Gerenderte Referenz inklusive Pico vermessen, Geometrie höchstens 1 px Abweichung. Textglättung getrennt prüfen. Automatische Plattformstile verändern dadurch die Bedienflächen nicht. Referenzvergleich am Pi bleibt offen. |
| R03 | Wischen aktiviert einen Titel oder Touch und Maus lösen doppelt aus | Nur einen Aktivierungsweg pro Control; Flickable/Tap-Erkennung, Pointer-Grabbing bei Slidern, keine zusätzlichen globalen Mausaktionen. Pointertests und tatsächliche Touchgesten am Pi. Die Ereignisverarbeitung unterscheidet Auswahl und Scrollen. |
| R04 | Falsche Ordnerinhalte, Sortierung oder gleichnamige Dateien verwechselt | Vorhandenen Tokenvergleich portieren, ICU-Kollation de-DE mit Basissensitivität, stabile Gleichstände, vollständige Pfade als Identität; Verzeichnisaufnahme und Playlist unterscheiden. Referenzsortierung und Ordnerfixtures testen. Keine pauschale alphabetische Sortierung. |
| R05 | Falsche Soundkarte, L/R vertauscht oder Ausgangspegel verändert | Standardausgabe zunächst beibehalten, kein erzwungenes ALSA-hw-Gerät und keine automatische Normalisierung/Kanalumordnung. Linearen Gain auf kubische mpv-Skala abbilden: 100*cbrt(v); 0,75 ergibt 90,856. Ausgabemessung und Kanaltest; tatsächlichen Ausgang erst am Gerät bestätigen. So verhindert die Implementierung den bekannten Pegelfehler, Hardware-Routing erfordert die Geräteabnahme. |
| R06 | GUI/Dateiscan blockiert Audio oder Cache erschöpft den RAM | Scan im Worker, Audiodecodierung in libmpv, nur ausgewählten Titel vorbereiten, WAV-Cache bis 20 MiB, separater Demuxerpuffer bis 8 MiB/30 s, kein Diskcache. Logs bündeln und rotieren. Die Bereitschaft erfordert mehr als Metadaten. Große/sparse WAVs, Lasttests und zweistündige Geräteprobe. Das Cachebudget gilt für WAV-Kopien im RAM. |
| R07 | Alte Ladeantworten, Abbruch oder EOF starten falschen Titel / Autoplay | Ein Controller; Ladegeneration und Playlist-Eintrags-ID; Stop-Bestätigung als Barriere zwischen Dateien; nur reguläres aktuelles EOF schaltet weiter. Keine automatische Wiedergabeliste, kein Neustart bei null. Fake-Ereignisfolgen und schnelle reale libmpv-Ladevorgänge prüfen verspätete Ereignisse. |
| R08 | GPIO-Nummerierung/Entprellung ändert Tasterverhalten | BCM27 ausdrücklich konfigurieren, Pull-up prüfen, Low-Flanke, 12 ms stabil für Drücken und Loslassen. Halten wiederholt nicht, Initialzustand wird eingelesen. Simulierte Prellfolgen/Start bei gehaltenem Taster und Gerätetest; bei Fehler kein anderer Pin als Ersatz. |
| R09 | Falsche Qt-Thread-/Objektverwendung verursacht Absturz | GUI-Modelle nur im GUI-Thread, Worker-Ergebnisse über geordnete Verbindungen, keine GUI-Zugriffe aus libmpv-Callbacks. Beim Ende erst Eingaben/Tasks stoppen, dann Audio/GPIO freigeben. Wiederholte Wechsel-/Abbruchtests und Sanitizer. Definierter Besitz verhindert Zugriffe auf bereits freigegebene Objekte. |
| R10 | Mac-Build läuft, Pi nicht; Update zerstört Rückkehrmöglichkeit | Reale Qt-/libmpv-/gpiod-Distrobibliotheken, ARM32/ARM64-Buildmatrix; OS/Module vorab prüfen. Getrennte Release-Verzeichnisse, Tests vor Aktivierung, atomare Symlinks, vollständige Browser-Sicherung für erste Migration, Rückkehr über vorheriges Release. Fehler-Injektion für Download, Pakete, Build und Rollback. CI-Konfiguration ist kein bereits bestandener ARM-Nachweis. |

## Umsetzung

Die C++-Controller-Schnittstelle enthält Ordner-/Titelauswahl, Play/Pause, Vor/Zurück, Seek als Anteil 0–1, Lautstärke als linearen Gain 0–1 und Beenden. Sie liefert Modelle, Auswahl, Zustand, Position/Dauer in Sekunden, Bereitschaft, GPIO und Fehler. Zustände: idle/loading/ready/playing/paused/buffering/error. Benutzerabsicht und tatsächlich gemeldeter Playerzustand werden getrennt geführt.

Karten: 270/230/230 px breit, jeweils 420 px hoch; Kopf 67 px, Wiedergabetasten 60×60 px, Listen maximal 300 px, Sliderbereich 28 px, Schließen 32×32 px. Die bisherige CSS-Geometrie und die Pico-Grundschrift bei 800 px werden berücksichtigt. Keine automatische Neuanordnung. Statische Farben und Formen werden aus der Bestandsoberfläche übertragen; pixelidentische Rasterung unterschiedlicher Schrift-/Emoji-Renderer ist nicht zugesichert.

libmpv lädt pausiert. Die Bereitschaft erfordert geöffneten Audioausgang und vorbereitete Samples sowie eine vollständige RAM-Quelle, ausreichend Vorlauf, gefüllten Demuxerpuffer oder dessen Dateiende. Der RAM-Cache priorisiert den aktuellen, nächsten, vorherigen und optional übernächsten Titel. Das Budget beträgt insgesamt 20 MiB und 8 MiB je Datei, damit drei WAVs zu je 6 MiB hineinpassen. Bei 64–127 MiB verfügbarem RAM wird nur der ausgewählte Titel übernommen, unter 64 MiB entstehen keine neuen RAM-Kopien. Der separate Demuxerpuffer hat 8 MiB und 30 Sekunden Vorlauf. Für libmpv setzt der Prozess `LC_NUMERIC=C` und behält die Qt-Sprache Deutsch. Nach 15 Sekunden ohne Bereitschaft sichtbarer Fehler. Fehler startet keinen Titel neu und überspringt keinen Titel. Erneute Titelwahl ist ein bewusster neuer Versuch. Standard-Audioausgabe nutzen; explizites Gerät erst nach Identifikation über lokale Konfiguration festlegen. Soundkarte und Treiber sind noch unbekannt.

Der Ordnerdialog darf systembedingt anders aussehen. Symlink-Verzeichnisse werden nicht verfolgt, um Zyklen und einen Zugriff außerhalb der Bibliothek zu vermeiden. Die tatsächlichen Songdateien werden nicht geändert.

Der Update-Shortcut holt den Git-Stand. Der Start-Shortcut prüft Abhängigkeiten und baut neue Releases mit einem Compilerprozess auf dem Pi. Der aktive Stand bleibt bei Fehlschlägen startfähig. Python dient dem Starter, Installer und Diagnoseexport. Der Build-Hook des alten npm-Updaters sichert seine Laufzeitdateien und merkt den Git-Stand vor. Bei ausgefallenem Hook übernimmt der neue Starter die Vorbereitung.

## Freigabe

Jede F01–F20 erhält Testergebnis und Risikozuordnung. Pflichtprüfungen: C++/QML/Audio/Updater-Tests, Bildvergleich, ARM32/ARM64, Systemdialog und echtes Touchdisplay, 40 GPIO-Starts und 20 Fortsetzungen, Soundkarte/Kanäle/Pegel/Anfang und Startlatenz, mindestens zwei Setlists und zwei Stunden Laufzeit, Diagnoseexport und praktisch geprüfter Rollback.

Fehlende oder fehlgeschlagene Geräteprüfungen bleiben ausdrücklich offen. Alle Funktionen, die richtige Ausgabe und das normale Bedienverhalten müssen vor Freigabe bestätigt sein. Kein Test kann Hardware-, USB- oder Stromversorgungsfehler für alle zukünftigen Auftritte ausschließen.
