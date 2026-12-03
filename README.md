# Raspberry Pi WAV Player — native Version 2

Native Touchanwendung für Raspberry Pi 3B und **800 × 480 Pixel im Querformat**. C++17/Qt Quick stellen die Oberfläche dar, libmpv übernimmt Audio, libgpiod den Taster an **BCM 27** (Pull-up, Low aktiv, 12 ms Entprellung). Chromium, Node und Python werden während der Wiedergabe nicht benötigt. Python 3 dient dem Updater und Diagnoseexport.

Die bisherige Svelte-Oberfläche, `server.js` und `button.py` bleiben als Vergleichsreferenz im Repository. Die native Anwendung enthält keinen Browser-Audiomodus. Eine Rückkehr erfolgt über ein vollständiges vorheriges Release.

**Vor Auftritten ist die Geräteabnahme erforderlich.** Native Entwicklung und Tests am Mac bestätigen weder Soundkarten-Routing noch Touchkalibrierung oder Aussetzerfreiheit auf dem Pi. Anforderungen und die 10 Risiken/20 Funktionen: [docs/PLAN.md](docs/PLAN.md). Gerätetest: [docs/ACCEPTANCE.md](docs/ACCEPTANCE.md).

## Bedienung

Stammordner wählen. Die Ordnerkarte zeigt die direkten Unterordner, die Playlist rechts die WAV-Dateien des aktuellen Ordners. Ein Tipp öffnet einen Unterordner, **↑** führt eine Ebene nach oben. Der Ordnerwechsel stoppt die Wiedergabe und bereitet den ersten Titel bei 0:00 vor. Titelwahl und Vor/Zurück stoppen ebenfalls und bereiten den gewählten Titel bei 0:00 vor. Play/Pause am Bildschirm oder am Taster setzt an derselben Stelle fort. Am regulären Songende wählt der Player den nächsten Titel und wartet auf Play.

Die Lautstärkeskala zeigt 0, 25, 50, 75 und 100 mit Zwischenstrichen alle 5 Prozentpunkte. Neben „Lautstärke“ steht der eingestellte Wert. Bei jedem Programmstart beträgt er 75 %. Der Regler wirkt in Schritten von einem Prozentpunkt auf den linearen Pegel.

Auf dem Pi wird der Cache beim Laden des Ordners und bei der Titelauswahl im Hintergrund aktualisiert, auch wenn am Songende automatisch der nächste Titel ausgewählt wird. Während der Vorbereitung bleibt die Navigation über die Titelliste und Vor/Zurück verfügbar. Eine kleine Statuszeile zeigt die Bereitschaft an. Sobald der gewählte Titel bereitsteht, lädt der Player beim Warten auf Play zuerst den nächsten, dann den vorherigen und bei Platz den übernächsten Titel. Play beendet laufendes Nachladen. Bei manueller Pause bleibt der Cache erhalten. Das Budget von 20 MiB reicht für drei Titel zu je 6 MiB, bei knappem RAM verkleinert der Player den Cache. Dateien über 8 MiB oder ohne Platz im Cache spielen mit begrenztem Vorlauf vom Datenträger.

## Raspberry Pi: Installation und Start

Unterstützt: Raspberry Pi OS auf Debian **12/13**, ARM32/ARM64; Qt **6.4+**, libmpv **0.35+** (Client-API 2.0), libgpiod **1.6 oder 2.x**. Kein automatisches OS-Upgrade. Die Anwendung läuft als Desktopbenutzer, nicht als root. GPIO-Berechtigungen müssen vorhanden sein; fehlende Berechtigungen erscheinen als GPIO-Fehler.

Vor der ersten Aktualisierung den alten Player über **×** schließen. Die bestehenden Desktop-Verknüpfungen zeigen direkt auf `aos_setup.sh` (Update) und `aos.sh` (Start). Beide funktionieren ohne Argumente, auch aus einem anderen Arbeitsverzeichnis. Das rahmenlose Vollbild füllt das Display. Die 800 × 480 große Bedienoberfläche beginnt oben links. Auf größeren Displays bleibt der übrige Platz frei. Bei weniger Platz verkleinert sich die Oberfläche proportional. Das **×** oben rechts in der Bedienoberfläche beendet den Player.

1. **Update-Shortcut anklicken.** Er holt den neuen Stand per Git und merkt ihn vor. Die npm-Brücke des alten Updaters sichert die vorhandene Browserinstallation. Wenn der alte Updater die Brücke übersprungen hat, kann der Start sie nachholen.
2. **Player-Shortcut anklicken.** Beim ersten Start nach dem Update prüft der Player OS, Architektur und Paketversionen. In einem automatisch geöffneten Installationsfenster bestätigt ihr bei Bedarf die Paketinstallation. Nach Build und Selbsttest startet die native Oberfläche.
3. **Gerätetest durchführen.** Bei einem Abbruch steht die gesicherte Version zur Auswahl. Der Player-Shortcut kann den Installationsversuch erneut starten.

```sh
./aos_setup.sh             # GitHub-Stand für den nächsten Start vormerken
./aos.sh                   # Player starten, bei Bedarf Erstinstallation durchführen
./aos_setup.sh --rollback  # vollständige vorherige Version aktivieren
./aos.sh --diagnostics     # ZIP für die Diagnose erzeugen
```

Der Normalstart prüft die Laufzeitpakete lokal und startet direkt. Die Start- und Update-Skripte setzen UTF-8 für Python. APT und Compiler kommen bei einer neuen Version oder fehlenden beziehungsweise zu alten Paketen zum Einsatz. Wenn die APT-Vorschau Paketentfernungen vorsieht, meldet der Installer die betroffenen Namen und bricht vor der Installation ab. Der neue Updater lädt `origin/main` und baut aus einem separaten Git-Archiv. Aktive und vorherige Releases liegen unter `.aos/current` und `.aos/previous`, Startfehler unter `.aos/logs/startup.log`. Zur lokalen Entwicklung lässt sich mit `./aos_setup.sh --local` direkt bauen.

## Entwicklung auf dem Mac

```sh
brew install cmake pkgconf qtbase qtdeclarative qtsvg mpv
sh scripts/build-native.sh -DAOS_GPIO=OFF
./build/aos-player --simulate-gpio
```

Der lokale Build startet im Vollbild. `--windowed` öffnet das 800 × 480-Testfenster. Die Leertaste simuliert mit `--simulate-gpio` den Taster. `aos.sh` öffnet das aktive Release unter `.aos/current`. Mit `./aos_setup.sh --local` wird dieses Release aus dem aktuellen Projektstand gebaut und aktiviert. Der vollständige WAV-Cache und die Startlatenz mit dem echten Taster werden auf dem Pi geprüft. Beim normalen Start wird eine Songbibliothek erst nach Ordnerwahl geöffnet.

```sh
./build/aos-player --windowed --simulate-gpio --root /Pfad/zur/Testbibliothek
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software AOS_AUDIO_DRIVER=null \
  ./build/aos-player --self-test
python3 -m unittest discover -s scripts -p 'test_*.py' -v
```

Das Buildskript ergänzt Homebrew-Suchpfade für Qt, ICU und pkg-config. Direkte CMake-Builds müssen dieselben Suchpfade setzen. Auf dem Pi zuerst `python3 scripts/platform_deps.py`, dann das Buildskript ausführen. Der Pi-Build verwendet die Laufzeitbibliothek `libmpv2`. Fehlt der Client-Header, holt der Installer ihn über APT in den Buildordner. Das Entwicklungspaket und seine zusätzlichen Abhängigkeiten bleiben aus der Paketinstallation heraus. Tests mit echtem libmpv verwenden den Null-Ausgang und benötigen keine Soundkarte. Bildartefakte entstehen unter `build/artifacts`. Die ARM-/Distro-Buildmatrix steht in `.github/workflows/native.yml`.

## Audio und Diagnose

Wenn sich beim Klick auf die Desktop-Verknüpfung kein Fenster öffnet, stehen Fehler des Starters in `.aos/logs/startup.log` und frühe Terminal- und Programmfehler bei Desktop-Starts in `.aos/logs/launcher.log`. Für einen sichtbaren Installationsversuch ein Terminal auf dem Pi-Desktop öffnen und im Projektordner `./aos.sh 2>&1 | tee "$HOME/aos-start-pi.log"` ausführen. Die Ausgabe enthält auch Fehler von APT und beim Kompilieren.

Standardmäßig wird das Standard-Audiogerät der Sitzung verwendet. Keine feste ALSA-Karte, Normalisierung oder neue Abtastrate wird erzwungen. Nach Identifikation kann in `.aos/settings.ini` gesetzt werden:

```ini
[audio]
device=pulse/GERAETENAME
```

Der Wert muss einem von libmpv aufgeführten Gerätenamen entsprechen; keine Platzhaltereinstellung unverändert übernehmen. Für Entwicklung sind `AOS_AUDIO_DEVICE` und `AOS_AUDIO_DRIVER` verfügbar. `AOS_AUDIO_DRIVER=null` dient ausschließlich Tests und liefert keinen Ton.

Native Logs: `.aos/logs/native.log`, begrenzte Warteschlange und Rotation mit drei Vorgängern. Der Diagnoseexport enthält Geräte-/Systemangaben, Audioinitialisierung und begrenzte Logauszüge, keine WAV-Daten. Er kann lokale Dateipfade enthalten und wird nicht automatisch versendet. Fehlende Zugriffsrechte bei Kernelmeldungen werden im Bericht sichtbar.

## Verzeichnisstruktur

- `native/src`: Controller, Dateibibliothek, libmpv, GPIO, Diagnose und Einstieg.
- `native/qml`: feste Touchoberfläche; `native/tests`: Logik-, Audio- und Oberflächentests.
- `scripts`: Build, Paketprüfung, atomarer Updater, Diagnoseexport und Updatetests.
- `docs`: vollständiger Plan und Geräteabnahme.
- `rasp_wav_player`, `server.js`, `button.py`: bisherige Webanwendung als Referenz.

Für einen Referenzbuild der alten UI: `npm run install:ui` und `npm run build:ui`. Diese Befehle sind kein nativer Build.
