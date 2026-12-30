#!/bin/sh
# Vorschau neu erzeugen: build.sh <Arduino-Ordner "libraries" mit lvgl, JPEGDEC, AnimatedGIF, ArduinoJson> [Arbeitsordner]
set -e
LIBS=$(cd "$1" && pwd); LVGL=$LIBS/lvgl; ROOT=$(cd "$(dirname "$0")/../.." && pwd); B=${2:-$(mktemp -d)}
mkdir -p "$B/obj" "$B/ppm"
export LVGL ROOT B
JOBS=$(getconf _NPROCESSORS_ONLN)
FLAGS="-O1 -w -DLV_CONF_INCLUDE_SIMPLE -I$ROOT/setup -I$LVGL"
export FLAGS
if [ ! -f "$B/lvgl.a" ] || [ "$ROOT/setup/lv_conf.h" -nt "$B/lvgl.a" ]; then
  (cd "$LVGL" && find src -name '*.c') | xargs -P "$JOBS" -I{} sh -c 'cc $FLAGS -c "$LVGL/{}" -o "$B/obj/$(echo {} | tr / _).o"'
  rm -f "$B/lvgl.a"; ar rcs "$B/lvgl.a" "$B"/obj/*.o
fi
K="$ROOT/firmware/Knob"
V="$ROOT/tools/vorschau"
for f in "$K"/icons.c "$K"/emojis.c "$K"/font_m16.c "$K"/font_b??.c "$V/demo_photos.c" "$K/gif_decoder.c"; do cc $FLAGS -I"$LIBS/AnimatedGIF/src" -c "$f" -o "$B/$(basename "$f").o" & done; wait
# Bibliothek ohne Sanitizer: sie liest absichtlich unausgerichtet
c++ -std=c++17 $FLAGS -c "$LIBS/JPEGDEC/src/JPEGDEC.cpp" -o "$B/jpegdec.o"
c++ -std=c++17 -g -fsanitize=address,undefined $FLAGS -I"$LIBS/JPEGDEC/src" -I"$LIBS/ArduinoJson/src" \
  "$K/ui.cpp" "$K/ring.cpp" "$K/model.cpp" "$K/photo.cpp" "$K/gif.cpp" "$V/demo.cpp" "$V/main.cpp" "$B"/*.o "$B/lvgl.a" -o "$B/vorschau"
"$B/vorschau" "$B/ppm"
python3 "$ROOT/tools/vorschau/sheet.py" "$B/ppm" "$ROOT/doc/vorschau.png"
