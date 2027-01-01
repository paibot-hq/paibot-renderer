#!/usr/bin/env bash
# Called by ../export.sh: draws the pictures, starts again when the chip gives no answer, then makes the film
set -eu
set -o pipefail
out=$1
shift
dir="$out.frames" frames=1 start=0 rate=${RATE:-30}
previous=""
for option in "$@"; do
    case "$previous" in
        --frames) frames=$option ;;
        --start) start=$option ;;
        --out) echo "--out is set by export.sh" >&2; exit 1 ;;
    esac
    previous=$option
done
if [[ ! "$frames" =~ ^[1-9][0-9]*$ || ! "$start" =~ ^(0|[1-9][0-9]*)$ ]]; then
    echo "Invalid --frames or --start" >&2
    exit 1
fi
make city-hq >&2
finished() { find "$dir" -name '*.ppm' 2>/dev/null | wc -l; }
same=0 last=-1
# After two failures at the same place: a pause and smaller pieces. The picture stays the same.
while true; do
    extra=()
    if (( same >= 2 )); then extra=(--tile 16); fi
    status=0
    ./paibot-city-hq "$@" ${extra[@]+"${extra[@]}"} --out "$dir" || status=$?
    if (( status == 0 )); then break; fi
    if (( status != 3 )); then exit "$status"; fi
    count=$(finished)
    if (( count == last )); then same=$((same + 1)); else same=0; fi
    last=$count
    if (( same >= 30 )); then echo "The chip failed too often. Finished pictures: $dir" >&2; exit 3; fi
    echo "Starting again, finished pictures: $count" >&2
    if (( same >= 2 )); then sleep 40; else sleep 3; fi
done
ffmpeg -v error -stats -nostdin -n -framerate "$rate" -start_number "$start" -i "$dir/%05d.ppm" -frames:v $((frames - start)) \
    -vf 'scale=out_color_matrix=bt709:out_range=tv,format=yuv420p' -c:v libx264 -preset slow -crf 15 \
    -colorspace bt709 -color_primaries bt709 -color_trc bt709 -movflags +faststart "$out"
