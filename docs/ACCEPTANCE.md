# Gerätetest vor der Freigabe

Der native Player ist erst nach diesem Test für Auftritte freigegeben. Ein Mac-Test ersetzt weder Touch-, GPIO- noch Soundkartentests. Eine erfolgreiche Probe ist keine Garantie gegen zukünftige Hardwareausfälle.

## Vor dem ersten Update

1. Außerhalb eines Auftritts testen. Bisherige Anwendung schließen.
2. Die vorhandene Browserinstallation einschließlich `rasp_wav_player/dist` und `node_modules` zur automatischen Sicherung liegen lassen. Die Installation auf dem Pi erfolgt einmalig beim Start nach dem Git-Update.
3. Git-Stand, Raspberry-Pi-OS-Version, tatsächlich verwendeten Audioausgang und die Ziele beider Desktop-Verknüpfungen notieren. Bei einer Verknüpfung auf eine kopierte Datei den Zielpfad zum Repository korrigieren; kein unbekanntes Desktop-Skript automatisch überschreiben.
4. Screenshot/Foto der bisherigen UI bei 800 × 480 und eine kurze Aufnahme mit Songanfang, Play/Pause und getrennten linken/rechten Kanälen erstellen. Browserzoom, Display-Skalierung und Schriftfamilie festhalten.

## Installation

Den vorhandenen Update-Shortcut anklicken, danach den vorhandenen Player-Shortcut. Der alte Updater merkt den Git-Stand über seine npm-Brücke vor. Der Player öffnet erforderlichenfalls selbst das Installationsfenster, prüft die Versionen und zeigt die Paketinstallation an. Erfolgsmerkmale sind die native Oberfläche und `.aos/current/release.json` mit `"engine": "native"`. Bei einem Abbruch kann die gesicherte Version gestartet werden. Ein erneuter Klick auf den Player wiederholt den Versuch.

## Prüfliste

Ergebnisse mit Datum, Commit und Name des Testers in eine Kopie dieser Tabelle eintragen. Zuordnung zu den Anforderungen in `PLAN.md`.

| Prüfung | Anforderung | Ergebnis |
|---|---|---|
| Desktop-Shortcut ohne Argumente öffnet rahmenloses Vollbild ohne sichtbare Desktop-Leiste. Bei 800 × 480 stimmen Geometrie und Touchzuordnung. × beendet den Player | F01, F20, R02–R03 | OFFEN |
| Auf einem größeren Display beginnt die 800 × 480 große Bedienoberfläche links oben. Der übrige Bildschirm zeigt die Hintergrundfarbe | F01 | OFFEN |
| Karten, Schrift, Symbole, Farben, Tasten und Dialoge mit Referenz vergleichen; Geometrieabweichung höchstens 1 px | F01, F16–F19 | OFFEN |
| Systemdialog öffnen und abbrechen; danach bestätigte Ordnerwahl | F02 | OFFEN |
| Über zwei Unterordner einsteigen und mit ↑ zurückgehen. Jede Ebene zeigt ihre Unterordner und rechts nur ihre WAVs. Leere und entfernte Ordner prüfen | F03–F04 | OFFEN |
| Reihenfolge inklusive 01/1/2/10, A2/A10 und Umlauten gegen bestehende Bibliothek vergleichen | F05–F06 | OFFEN |
| Titelwahl, erneute Wahl desselben Titels, Vor/Zurück stoppen und setzen auf null | F07, F13–F14 | OFFEN |
| Play/Pause setzt an derselben Stelle fort. 40 GPIO-Starts und 20 Fortsetzungen an der Anlage messen. Für bereite Titel p95 ≤ 100 ms, kein Start über 200 ms | F08–F09 | OFFEN |
| Taster beim Programmstart gehalten, lang gehalten, schnell mehrfach betätigt | F09, R08 | OFFEN |
| Zeit, Seek bei 0/50/100 %, Verhalten bei Pause und Wiedergabe | F10–F11 | OFFEN |
| Lautstärkeskala per Touch prüfen, Startwert 75 % und Anzeige 0/25/50/75/100 %. Anlagenpegel mit alter Installation vergleichen | F12, R05 | OFFEN |
| Reguläres Songende und letztes Lied: nächster Titel ausgewählt, kein Autoplay | F15 | OFFEN |
| Lange Titel, Touchscrollen und Scrollposition bei Umlauf | F16–F17 | OFFEN |
| Frühe Startversuche während des Ladens führen später zu keinem Start | F18 | OFFEN |
| Bei Vorbereitung eines Titels erscheint die Statuszeile und Vor/Zurück kann direkt einen anderen Titel wählen | F13–F14, F18 | OFFEN |
| Für gecachte Folgetitel Zeit von regulärem Songende bis „Titel bereit“ messen, Ziel p95 ≤ 300 ms | F15, F18 | OFFEN |
| Ordner mit WAVs um 6 MiB laden. Bei Vor/Zurück und nach Songende im Log das Nachladen während der Wartezeit auf Play prüfen. Bei manueller Pause und Fortsetzen darf kein neuer Cache-Lesevorgang starten | F08, F13–F15, F18, R06 | OFFEN |
| Testordner mit defekter Datei: lesbare Meldung, Schließen/Escape, erneute Titelwahl möglich | F19 | OFFEN |
| Tatsächliche Soundkarte, Links/Rechts und vollständiger Songanfang stimmen; keine zusätzliche störende Start-/Pausenverzögerung | R05–R07 | OFFEN |
| Zwei vollständige Setlists, insgesamt mindestens zwei Stunden über den tatsächlichen USB-Datenträger | R06 | OFFEN |
| Schließen beendet Ton und gibt GPIO frei; kein Doppelstart; beide Desktop-Einstiege funktionieren | F20 | OFFEN |
| Zweiter Normalstart bei getrenntem Netzwerk funktioniert, ohne Build oder Paketinstallation | F20 | OFFEN |
| Rollback praktisch durchführen, alte Version starten und prüfen | F20, R10 | OFFEN |

Für Datenträger-Ausfalltests ausschließlich einen separaten Testdatenträger verwenden; nicht die während einer Probe verwendete Songbibliothek abziehen.

Für die Latenzmessung eine WAV mit hörbarem Signal ab dem ersten Sample verwenden. GPIO-Tasterreferenz und tatsächliches Audiosignal der Anlage auf derselben Zeitbasis erfassen. Die Logs zeigen zusätzlich GPIO-Entprellung, Ausgabe des Wiedergabebefehls, dessen Bestätigung und Vorbereitungszeit. Die Bestätigung ersetzt die Messung am Audioausgang nicht.

## Diagnose und Rückkehr

`./aos.sh --diagnostics` erzeugt ein ZIP mit begrenzten Logs und Geräteangaben. Songdateien werden nicht beigefügt. Es können lokale Dateipfade enthalten sein. Bei einem hörbaren Aussetzer Uhrzeit, Titel und Abspielposition notieren und möglichst eine Aufnahme beilegen. Das Paket wird nicht automatisch versendet.

Bei einer Abweichung die Anwendung schließen, `./aos_setup.sh --rollback` ausführen und über den bisherigen Starter öffnen. Rollback stellt die vollständige vorherige Softwareversion wieder her; es gibt keinen zweiten Audiomodus innerhalb der nativen Anwendung. Systempaketinstallationen werden nicht deinstalliert. Wurde keine vollständige Browserinstallation gesichert, darf keine erfolgreiche Rückkehr behauptet werden.

**Freigabe:** Alle F01–F20 erfüllt, offene Hardwareprüfungen abgeschlossen, keine ungeklärten Aussetzer, richtige Kanalzuordnung und Ausgangspegel, akzeptiertes Start-/Pausenverhalten. Tester und Datum ausdrücklich dokumentieren.
