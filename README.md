# STAGE Desktop · Windows 11 x64

Entwicklung auf Basis von STAGE 0.7 Build 69. Die Vorschau 0.2 enthält den erweiterten Windows-Mixer und neue Bearbeitungsfunktionen. Sie ist unsigniert und noch nicht am echten Keyboard oder unter Windows erprobt. Für Auftritte bleibt die bisherige Lösung maßgeblich.

## Erster Soundcheck

1. Das ZIP vollständig entpacken und eine laufende Vorschau schließen. Zum Aktualisieren im Setup „Ja“ wählen. Windows-Ausgang auf niedrigen Pegel stellen. Entweder STAGE.exe direkt öffnen oder STAGE-Setup.exe ausführen. Beim lokal erstellten Setup liegt das Programm anschließend im persönlichen Startmenü unter „STAGE Desktop Preview“. Zum Entfernen das Setup wieder öffnen und „Nein“ sowie die Bestätigung zum Entfernen wählen.
2. Unter Audioausgang zuerst den PC wählen und den MIDI-Eingang auf „Intern“ lassen. „Test-Set“ erzeugt vier Testloops bei 100 BPM im 4/4-Takt. Mit 1 starten, dann 2 vormerken. Der nächste Takt beginnt nach 2,4 Sekunden. Esc stoppt. Beim Ersetzen eines Sets bleiben die Originaldateien erhalten.
3. „Laden“ öffnet WAV, Yamaha-Audio-Style-Abschnitte oder einzelne Kronos-KSF-Samples. Das Quelltempo je Datei prüfen. Die obere BPM-Anzeige ist das Zieltempo. Pitch in Halbtonschritten ändern und durch Antippen der Zahl zurücksetzen. Klick zum Kontrollieren zuschalten.
4. Genos2 per USB vor Programmstart verbinden. Den passenden MIDI-Eingang auswählen, einen geladenen Platz antippen und am Keyboard starten. Die Anzeige sollte von „BEREIT“ zu „LIVE“ wechseln. Für die Wiedergabe über das Keyboard muss es separat als Windows-Audioausgang verfügbar sein. Ausgabewechsel stoppt die Wiedergabe.
5. „Set sichern“ speichert eine eigene .stagedesk-Datei mit den Audiodaten. „Öffnen / PCG“ liest sie wieder ein, importiert geeignete iPad-ZIPs oder prüft die Struktur einer PCG-Datei. Sets vor dem Beenden manuell sichern.

## Live spielen und aufnehmen

- Mit 1 bis 4 einen Platz starten. Ein Hauptloop ist zur selben Zeit aktiv. Wechsel sofort, zum nächsten Takt oder am Loop-Ende. Zuerst bei niedrigem Pegel testen. Die Verstärkung reicht pro Platz bis 200 % und am Master bis 400 %. Zu viel Verstärkung kann den Klang verzerren.
- „Live“ enthält Soundcheck, Übungstempo, Taktart und eine Setliste für diese Sitzung. F6 lädt das nächste Set mit Unterbrechung. F8 sperrt viele Änderungen. Esc beendet eine laufende Aufnahme, stoppt die Wiedergabe und sendet Stopps für alle MIDI-Kanäle am gewählten Ausgang.
- F9 startet den Mitschnitt des Mixes. Für ein Mikrofon oder ein Keyboard stattdessen „Live → Eingang aufnehmen“ öffnen. Die Auswahl des Geräts startet die Aufnahme sofort. F9 beendet und sichert sie als WAV. Maximal fünf Minuten, 48 kHz, Stereo, 16 Bit. Kein direktes Mithören des Eingangs. Für eine neue Aufnahme die vorige zuerst sichern oder verwerfen.
- Im MIDI-Menü den Ausgang für Registrierung, Klaviatur und Rhythmus wählen. Bei gewähltem Eingang lassen sich Pedale und Tasten anlernen. Das Pattern hat vier Reihen mit je 16 Schritten. Die Ausgabe läuft in einem eigenen Thread. Bei einer längeren Clock-Unterbrechung am Keyboard neu starten. Vor dem Senden von Skalen und Registrierungen die Einstellungen am Instrument sichern.

## Bearbeiten und übertragen

- „Bearbeiten“ öffnet die Werkzeuge für den gewählten Platz. Zur Auswahl im Wellenformfenster links und rechts klicken. Möglich sind unter anderem Normalisieren, Umkehren, Feinstimmung, Time Slice und eine Korrektur des Quelltempos anhand ganzer Takte. Für das Original eine Kopie behalten.
- „Export“ bietet WAV, Slice-Pakete, SFZ, DecentSampler, SoundFont und ein neues iPad-Projekt. „Yamaha“ enthält Style-Prüfung, Abschnittswechsel, AUS-Zuordnungen und STY Main A. „Kronos“ bietet eine Prüfung der PCG-Bänke, Sample-Export und SNG mit Vorlage. Vor dem Übertragen an ein Instrument immer mit Kopien testen.
- Desktop-Sets enthalten auch Pattern, MIDI-Zuordnungen und AUS-Ziele. Alte 0.1-Sets unter einem neuen Namen sichern. Für das iPad werden vier WAV-Plätze mit ausgewählten Einstellungen in einem neuen Genos2-Projekt abgelegt. Das Originalprojekt behalten. Effekte, komplexe Raster, eigene Styles und weitere Projektdaten lassen sich beim Austausch verlieren. Importiert werden unkomprimierte Build-69-Projektpakete mit WAV-Audio. Grenzen sind 256 MiB je einzeln geladener WAV, 512 MiB bei importierten Projektmedien und 1 GiB je Desktop-Set.

## Grenzen dieser Vorschau

Windows 11 und die echten Instrumente sind noch nicht getestet. Die Zeitanpassung der Loops bleibt experimentell. TESTS.md beschreibt die Simulation. Noch offen sind unter anderem die vollständige Spurentrennung, Mehrspuraufnahme und Overdubs, Auto-Sampling, Ribbon, vollständige Voice-, Style-, Bank- und Combi-Editoren sowie verlustfreier Projektaustausch. FeatureCatalog.json beschreibt die Apple-Ausgangslage samt Planungs- und Testpunkten. Keine Musik oder Modellgewichte mitgeliefert.

## Entwicklung

Der Linux-Build verwendet GCC 14 und GNU binutils 2.44 mit x64-Windows-Aufrufkonvention. Er bindet nur die in der Vorschau verwendeten Kernfunktionen ein. Der alternative MSVC-Build mit CMake, zlib und Inno Setup ist für einen Windows-Runner vorbereitet. Dieser erzeugt eine eigene Installation und ist noch nicht validiert.

    python3 tools/cross.py
    python3 tools/verify.py
    bash tools/sim.sh

Die Build-Produkte liegen in dist. Die Strukturprüfung prüft unter anderem die Imports und den eingebetteten Programmstand im Setup. Die Simulation ruft die Bedienlogik mit nachgebildeten Eingaben auf. Für die vollständigen C++-Tests mit CMake gelten die folgenden Befehle.

    cmake -S . -B build/native
    cmake --build build/native --config Release
    ctest --test-dir build/native -C Release --output-on-failure

Windows- und Hardwaretest stehen aus. Nur mit Kopien eigener Dateien testen.
