#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
mkdir -p build/sim
g++ -Icore -Isrc -std=c++20 -ffunction-sections -fdata-sections -O2 -c tests/simulation.cpp -o build/sim/simulation.o
cat >build/sim/main.cpp <<'CPP'
extern "C" void simulate();
int main(){simulate();}
CPP
# Dummy inactive OS entry points reachable through the shared dispatcher.
for symbol in $(nm -u build/sim/simulation.o | awk '$2 ~ /^[A-Z]|^midiIn|^waveOut/ {print $2}'); do
    echo "extern \"C\" long $symbol(){__builtin_trap();}" >>build/sim/main.cpp
done
g++ -std=c++20 -O1 -Wl,--gc-sections -o build/sim/test build/sim/main.cpp build/sim/simulation.o core/{StageCore,Metronome,CRC32,KorgImport,KronosPCG,YamahaAUS}.cpp
build/sim/test
echo "Live controls and simulated MIDI passed"
