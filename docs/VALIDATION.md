# Prüfstand der nativen Umsetzung

Stand: 3. Dezember 2026. Entwicklung auf Apple Silicon/macOS, Qt 6.12.1, libmpv aus mpv 0.42.0. Noch keine Gerätefreigabe für Raspberry Pi oder Auftritte.

## Erststart und geringer Startverzug

- Der alte native Build scheiterte mit `de_DE.UTF-8` bei `mpv_create()`. Der korrigierte Build besteht unter derselben Locale alle vier CTest-Suiten und den Starttest. In einem separaten Release mit Leerzeichen im Pfad wurden Installation, Startskript und pausierte Vorbereitung einer WAV mit Umlauten geprüft.
- Das Original-`aos_setup.sh` aus `cdff992` wurde unter `dash` mit einem lokalen Git-Remote ausgeführt. Es hat die neuen Dateien geholt, den Browserstand einschließlich gebauter Oberfläche und Node-Laufzeitdateien gesichert und den nativen Stand vorgemerkt. Der Test ersetzte den Legacy-Paketdownload durch vorbereitete Testpakete.
- 16 Python-Tests prüfen den Updatepfad, Mindestversionen, den Aufruf aus einem fremden Arbeitsverzeichnis ohne Argumente, Wiederholung nach Fehlern und Rollback. Der Normalstart-Test verlangt, dass ein installiertes Release nach der lokalen Prüfung direkt ausgeführt wird.
- Der Controller-Test prüft Nachladen nach Ordnerwahl, „Nächster Song“ und regulärem Songende sowie manuelles Pausieren ohne Cache-Aktivität. Eine WAV mit genau 6 MiB wurde auf dem Mac mit Testausgabe erfolgreich vorbereitet. Im automatisierten Mac-Lauf waren keine Audiogeräte verfügbar. Die Linux-Tests für den vollständigen Dateicache, die Cachegrenzen inklusive 6-MiB-Dateien und die Wiedergabe nach Entfernen der Originaldatei stehen in der Buildmatrix für Bookworm und Trixie auf armhf und arm64. Ihre Ausführung sowie die GPIO-/Audio-Messungen am Pi stehen aus.

## Lokal geprüft

- Nativer CMake-Debugbuild und separater Releasebuild über den tatsächlichen Updater.
- Vier CTest-Suiten: Dateibibliothek/Sortierung/Entprellung, Controller, echte libmpv-Audiointegration und gerenderte QML-Oberfläche.
- WAVs: 16/24/32-Bit-PCM und 32-Bit-Float, Mono/Stereo, 44,1/48/96 kHz; Sonderzeichen in Dateipfaden, defekte Datei, rasche Titelwechsel.
- Tatsächlich erzeugte PCM-Ausgabe bei 75 %: getrennte linke/rechte Kanäle und erwartete Signalabschwächung. Kein bloßer Vergleich zweier identischer Rechenfunktionen.
- Zehnminütige sparse WAV-Datei: korrekte Dauer und begrenzte Vorwärtspufferung, ohne die gesamte Datei im Speicher anzulegen.
- UI-Bilder bei 800 × 480, feste Kartenmaße, CSS-/Qt-Alpha-Konvertierung, lange Namen, Vor/Zurück per Pointer, Listenscrollen, kein Titelwechsel durch Ziehen, Fehlerwarteschlange und Escape. Keine QML-Laufzeitwarnungen in diesen Tests; plattformspezifische Font-Alias-Hinweise sind davon getrennt.
- `aos.sh` ohne Argumente öffnete in einem isolierten Release das Vollbild. Auf dem simulierten 800 × 480-Display ergaben Vollbild und Testfenster identische Bilder. Im Vollbild löste die ×-Schaltfläche das Beenden aus.
- Auf simulierten Displays mit 800 × 480 und 1280 × 720 ist der Bedienbereich links oben pixelgleich. Der zusätzliche Platz zeigt die Hintergrundfarbe. Bei 640 × 360 passt die verkleinerte Oberfläche in den Bildschirm und × bleibt bedienbar.
- Im Pointertest zeigt ein noch ladender Titel seinen Status in der Player-Karte. Vor/Zurück bleibt verfügbar. Ein früher Startversuch löst auch nach der Vorbereitung keine Wiedergabe aus.
- AddressSanitizer und UndefinedBehaviorSanitizer: die vier CTest-Suiten bestehen.
- Die Updatertests simulieren Aktivierung und Rollback, ungültige Releases, fehlende Vorgängerversionen, Build-/Paket-/Downloadfehler, fehlgeschlagenen atomaren Wechsel und die Sperre bei laufendem Player.
- Die reale lokale Installation erstellt einen getrennten Build, führt Tests und Startprüfung aus und aktiviert erst anschließend. Die Browser-Sicherung und der Hin-/Rückwechsel der Release-Verknüpfungen wurden praktisch geprüft; die alte Raspberry-GPIO-/Chromium-Anwendung wurde auf dem Mac nicht als funktionsfähig ausgegeben.
- Der GPIO-Code kompiliert gegen die offiziellen libgpiod-Header 1.6.3 und 2.2.1. Gepufferte Ereignisse verwenden die monotonen Kernel-Zeitstempel: verzögert verarbeitete gültige Drücke gehen im Regressionstest nicht verloren, Prellen erzeugt keinen Druck. Dies ist eine API-/Logikprüfung auf dem Mac, kein echter GPIO-Test.
- Diagnose-ZIP erzeugt und Inhalt kontrolliert; Shell- und Python-Syntax geprüft.

Reproduzieren:

```sh
sh scripts/build-native.sh -DAOS_GPIO=OFF
python3 -m unittest discover -s scripts -p 'test_*.py' -v
```

Sanitizer: separaten CMake-Build mit `-DAOS_SANITIZE=ON` konfigurieren, bauen und dessen CTest-Suiten ausführen. Qt-/Homebrew-Suchpfade wie im Buildskript übernehmen.

Bildartefakte: `build/artifacts/empty.png`, `playlist.png`, `error.png`. `--windowed --screenshot DATEI` erstellt eine Programmvorschau bei 800 × 480. `--root TESTORDNER` öffnet eine separate Testbibliothek. Testartefakte und lokale Releases werden nicht eingecheckt.

## Noch offen — keine bestandenen Tests behaupten

- Die GitHub-Actions-Matrix für Debian 12/13 und ARM32/ARM64 ist eingerichtet, aber in dieser lokalen Sitzung nicht auf GitHub ausgeführt.
- Raspberry Pi 3B: tatsächlicher Build/Start mit den dortigen Paketen, GPU-/Fenstersystem, Touchkalibrierung, GPIO-Berechtigungen und physischer Taster.
- Soundkarte, tatsächlicher Audioausgang, Links/Rechts, Pegelgleichheit und Start-/Pausenverzögerung an der Anlage.
- Mindestens zwei Setlists und zwei Stunden Wiedergabe vom tatsächlichen USB-Datenträger.
- Vollständiger Vergleich mit der bisherigen UI auf dem Display. Die bestehende Web-UI wurde gebaut, die Browser-Verbindung für den gerenderten Vergleich war in dieser Sitzung nicht verfügbar. Die native Referenz übernimmt daher zunächst die belegten CSS-/Pico-Maße. Geometrie, Schriften, Symbole, Farben, Systemdialog und Touch müssen am Pi verglichen werden; pixelidentische Rasterung ist nicht zugesichert.
- Desktop-Verknüpfungen auf dem Gerät und vollständiger Start der dortigen Vorgängerversion nach Rollback.

Abnahmeprotokoll: [ACCEPTANCE.md](ACCEPTANCE.md). Vollständige Funktions-/Risikozuordnung: [PLAN.md](PLAN.md).
