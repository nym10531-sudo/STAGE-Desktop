# Prüfung · Windows 0.2

Stand 23. Dezember 2026. Der Teststand besteht aus dem übernommenen Kern, der Portierung und Windows-API-Aufrufen. Die Portierung ist im Aufbau.

| Test | Ergebnis |
| --- | --- |
| C++-Kern aus Build 69 mit den Windows-Anpassungen | Bestanden unter Linux |
| 90 Grenzfälle der MIDI-Clock | Bestanden |
| 100 BPM, 4/4, 10 × 28 Takte, zehn einzeln ausgelassene Clock-Impulse | Im Modell bei idealer Audiouhr rund 2 ms Endabweichung. Keine Latenzmessung am Gerät. |
| Decoder, Mixer, Pegel, Taktwechsel, Tonhöhe und Set-Sicherung | Bestanden mit erzeugten Testsignalen |
| Simulation der Windows-Befehle, Bühnenmodus, Clock-Lücke, Entfernen eines vorgemerkten Clips | Bestanden mit nachgebildeten Geräteaufrufen |
| Eingang und Pattern | Mit simulierten Aufrufen geprüft, einschließlich fehlgeschlagenem Start, blockierter Rückgabe des Puffers, Esc, Pufferkorrektur und Note-Off beim Stoppen. Keine Messung des Thread-Timings. |
| Formate | WAV, MIDI, AUS, STY, KSF, SF2 und Paketstrukturen mit Testdaten geprüft |
| iPad-Paket | STAGE Desktop kann erzeugtes Testpaket öffnen. ZIP, WAV, JSON, IDs und Zuordnungen zusätzlich unabhängig gelesen. Swift-Import steht aus. |
| EXE und Setup | 64-Bit-Dateistruktur, Bibliotheksverweise, UTF-16-Filter und Identität des eingebetteten Programms geprüft |
| Ausführung unter Windows 11 | Offen |
| Installation, Deinstallation und Aktualisierung | Offen |
| USB-MIDI, Audio, Yamaha Expansion Manager, Genos2 und Kronos | Offen |

Die unabhängige Codeprüfung fand Probleme bei Dateifiltern, Speichern, Fokuswechseln, hängenden Noten, MIDI-Zeitstempeln und dem Umgang mit einer verlorenen Taktposition. Für diese Fälle wurden Korrekturen eingebaut. Ein bestandener Test der Datenstrukturen trifft keine Aussage darüber, ob ein Keyboard das erzeugte Paket akzeptiert.
