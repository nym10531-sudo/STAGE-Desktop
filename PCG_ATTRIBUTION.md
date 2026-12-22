# PCG container research attribution

KronosPCG.cpp is an independent, bounded C++ implementation of the container layout cross-checked against OpenKronos by Adrian Grassi:
https://github.com/adriangrassi/openkronos (src/core/pcg/pcg.ts, library.ts).
Scripts/generate_kronos_fields.ts additionally derives its text-table parser
from OpenKronos scripts/gen-params.ts. Resources/KronosProgramFields.json
contains generated factual addresses, bit ranges and parameter bounds from
the public KORG MIDI Implementation text tables. The manufacturer documents,
factory PCGs/SNGs and audio samples are not bundled in this source package.
The upstream modules are MIT licensed. The following notice is retained for their contribution to the port:
MIT License

Copyright (c) 2026 OpenKronos contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.


## Build 32 – Set-Listen/Übertragen

Nur Formatfakten (kein Code übernommen) aus: DIY-KORG-KRONOS-EDITOR Formatnotizen (github.com/jens-goes-mad/DIY-KORG-KRONOS-EDITOR.public, PolyForm Noncommercial), kronut (github.com/jimm/kronut, Set-List-SysEx), KORG KRONOS Parameter Guide (Bank-Select-Tabelle, Modus-SysEx).


## Build 33 – Drum Kits / Wave Sequences

Nummerierung (INT 0–39 + 16 je USER-Bank; INT 0–149 + 32 je USER-Bank) und Verweis im MS-Number-Feld nach den Formatnotizen des DIY-KORG-KRONOS-EDITOR (§5.10, §2.2). Nur Fakten, kein Code.

## Build 33 – Loop-Analyse

Core/LoopAnalysis.cpp ist eine eigene Umsetzung veröffentlichter Verfahren (Onset-Flux je Band; Beat-Tracking per dynamischer Programmierung nach D. P. W. Ellis, „Beat Tracking by Dynamic Programming“, 2007). Kein fremder Code.
