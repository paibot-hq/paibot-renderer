#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
[[ -x ./paibot-renderer ]] || { echo "Run make first" >&2; exit 1; }

reject() {
    local status=0 message
    message=$(./paibot-renderer "$@" 2>&1 >/dev/null) || status=$?
    if [[ $status != 1 || -z "$message" || "$message" == *"Metal GPU unavailable"* ||
          "$message" == *"--hq needs a GPU"* ]]; then
        echo "Expected an option error for $* (exit $status, $message)" >&2
        exit 1
    fi
}

reject --hq
reject --hq --frames
reject --hq --frames 0
reject --hq --frames 2x
reject --hq --frames 2147483648
reject --hq --frames 1 --samples
reject --hq --frames 1 --start
reject --hq --frames 1 --start 1
reject --hq --frames 2 --start 3
reject --hq --frames 2 one.obj two.glb
reject --hq --frames 2 model.gltf
reject --frames 2 --samples 32
reject --frames 2 --start 0
reject --frames 2 --part 0.5 1
reject --frames 2 --turn 90
reject --hq --frames 2 --turn
reject --hq --frames 2 --turn --portrait
for value in '' x 90x ' 90' +90 361 -361 nan inf 90deg --90; do
    reject --hq --frames 2 --turn "$value"
done
reject --hq --frames 2 --part
reject --hq --frames 2 --part 0.5
reject --hq --frames 2 --part 0.5 --portrait
reject --hq --frames 2 --part 0.8 0.5
reject --hq --frames 2 --part 0.5 0.5
reject --hq --frames 2 --part 0.50 0.54
reject --hq --frames 2 --portrait --4k --samples 32 --start 1 --smooth
for option in --nyc --photo --coaster --liberty --dolly --nocturne --bench --smoke --rt --gi --smooth --plain; do
    reject "$option" --hq --frames 2
done
for value in '' 8x -1 +2 ' 2' '2 ' 2.0 2147483648 99999999999999999999999999; do
    reject --hq --frames 20 --samples "$value"
    reject --hq --frames 20 --start "$value"
done
for value in '' -0.1 1.1 nan inf 0.5x ' 0.5' '0.5 ' +0.5 50%; do
    reject --hq --frames 2 --part "$value" 1
    reject --hq --frames 2 --part 0 "$value"
done
for value in 0 1 3 1023 1025 1026; do
    reject --hq --frames 2 --samples "$value"
done
echo "HQ option tests passed"
