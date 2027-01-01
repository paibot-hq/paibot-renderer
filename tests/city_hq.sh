#!/usr/bin/env bash
# Draws a small made-up street with the chip and with the processor and compares: bash tests/city_hq.sh PROGRAM DIR
set -eu
program=$1 dir=$2
"$program" --check
python3 tests/city_hq_scene.py "$dir/scene"
size=(--width 320 --height 180 --frames 3 --samples 16 --raw)
CITY_HQ_THREADS=${CITY_HQ_THREADS:-3} ./paibot-city-hq-cpu --city-hq "$dir/scene/film.txt" --out "$dir/cpu" "${size[@]}"
"$program" --city-hq "$dir/scene/film.txt" --out "$dir/chip" "${size[@]}"
python3 tests/city_hq_compare.py "$dir/cpu" "$dir/chip"
# a second run keeps finished pictures and adds the missing one
before=$(ls -l "$dir/chip/00000.pfm")
rm "$dir/chip/00001.pfm"
"$program" --city-hq "$dir/scene/film.txt" --out "$dir/chip" "${size[@]}"
[[ "$before" == "$(ls -l "$dir/chip/00000.pfm")" && -s "$dir/chip/00001.pfm" ]]
echo "city-hq test passed"
