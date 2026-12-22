# STAGE Desktop · Windows 11 x64

Entwicklung auf Basis von STAGE 0.7 Build 69. Die Vorschau 0.1 enthält den ersten Windows-Mixer. Sie ist unsigniert und noch nicht am echten Keyboard oder unter Windows erprobt. Für Auftritte bleibt die bisherige Lösung maßgeblich.

## Erster Soundcheck

1. Windows-Ausgang auf niedrigen Pegel stellen. Entweder STAGE.exe direkt öffnen oder STAGE-Setup.exe ausführen. Beim lokal erstellten Setup liegt das Programm anschließend im persönlichen Startmenü unter „STAGE Desktop Preview“. Zum Entfernen das Setup wieder öffnen und „Nein“ sowie die Bestätigung zum Entfernen wählen.
2. Unter Audioausgang zuerst den PC wählen und den MIDI-Eingang auf „Intern“ lassen. „Test-Set“ erzeugt vier Testloops bei 100 BPM im 4/4-Takt. Mit 1 starten, dann 2 vormerken. Der nächste Takt beginnt nach 2,4 Sekunden. Esc stoppt. Beim Ersetzen eines Sets bleiben die Originaldateien erhalten.
3. „Laden“ öffnet WAV, Yamaha-Audio-Style-Abschnitte oder einzelne Kronos-KSF-Samples. Das Quelltempo je Datei prüfen. Die obere BPM-Anzeige ist das Zieltempo. Pitch in Halbtonschritten ändern und durch Antippen der Zahl zurücksetzen. Klick zum Kontrollieren zuschalten.
4. Genos2 per USB vor Programmstart verbinden. Den passenden MIDI-Eingang auswählen, einen geladenen Platz antippen und am Keyboard starten. Die Anzeige sollte von „BEREIT“ zu „LIVE“ wechseln. Für die Wiedergabe über das Keyboard muss es separat als Windows-Audioausgang verfügbar sein. Ausgabewechsel stoppt die Wiedergabe.
5. „Set sichern“ speichert eine eigene .stagedesk-Datei mit den Audiodaten. „Öffnen / PCG“ liest sie wieder ein, importiert geeignete iPad-ZIPs oder prüft die Struktur einer PCG-Datei. Sets vor dem Beenden manuell sichern.

## Abdeckung

- Vier Plätze, eine Hauptwiedergabe, Loop oder einmalig, sofortiger Einstieg, Wechsel zum nächsten Takt oder Loop-Ende, 8 Taktarten, Tastaturkürzel, Kanal- und Gesamtpegel mit Spitzenbegrenzung. Stereo mit 48 kHz über Windows Multimedia. Das Zeitdehnen mit überlappenden Audioabschnitten ist experimentell.
- MIDI-Start und -Stopp, Tempo, Taktposition und Erkennung einzelner Impulsverluste. Die Simulation des C++-Kerns bildet weder Treiberlatenz noch USB- und Fensterereignisse realistisch ab. Keine Zusage für den Gleichlauf des Gesamtsystems.
- iPad-Import liest die vier WAV-Plätze einschließlich Tempo, Pegel, Loop, Pitch und Ausschnitt aus unkomprimierten Build-69-Projektpaketen. Das Original bleibt unverändert. Kein Rückexport zum iPad. Andere Medien, Setlisten, Effekte, komplexe Raster, eigene Styles und weitere Projektdaten werden dabei nicht übertragen. Grenzen der Vorschau sind 256 MiB je einzeln geladener WAV, 512 MiB bei importierten Projektmedien und 1 GiB je Desktop-Set.
- Noch ausstehend sind insbesondere der vollständige Wellenform- und Slice-Editor, MIDI-Lernen und Pedale, Setlisten, Mehrspuraufnahme, Trennung von Spuren, alle Exportdialoge, Voice- und Style-Bearbeitung, vollständige Kronos-Bearbeitung, Registrierungen, Soundcheck und Anpassung der Oberfläche an Touch und Bildschirmgröße. Weitere PC-Ziele umfassen WASAPI/ASIO, mehrere parallele Spuren und Plug-ins.
- FeatureCatalog.json beschreibt die Apple-Ausgangslage samt Planungs- und Testpunkten. In core stehen auch iPad-Module, für die noch keine Windows-Bedienung besteht. Es werden keine Musikdateien und keine Modellgewichte mitgeliefert.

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
