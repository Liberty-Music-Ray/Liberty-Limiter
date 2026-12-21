#!/bin/sh
# Builds and runs the offline tests for Liberty Limiter (Linux or macOS, g++; the UI preview needs cairo).
set -e
cd "$(dirname "$0")"
g++ -std=c++17 -O2 -Wall -Wextra -pthread -o dsp_test dsp_test.cpp ../source/dsp/engine.cpp
./dsp_test
g++ -std=c++17 -O2 -pthread -o presets_test presets_test.cpp ../source/presets.cpp ../source/dsp/engine.cpp
./presets_test
if pkg-config --exists cairo 2>/dev/null; then
  g++ -std=c++17 -O1 -pthread -o ui_preview ui_preview.cpp ../source/ui/ui_core.cpp ../source/presets.cpp ../source/dsp/engine.cpp $(pkg-config --cflags --libs cairo)
  mkdir -p preview && ./ui_preview preview
fi
