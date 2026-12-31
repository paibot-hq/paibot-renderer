#!/usr/bin/env bash
set -eu
set -o pipefail
cd "$(dirname "$0")"
out=${1:-paibot-renderer.mp4}
if [[ -e "$out" ]]; then
    echo "Output already exists: $out" >&2
    exit 1
fi
shift $(( $# > 0 ? 1 : 0 ))
size=1920x1080
frames=600
portrait=0
for option in "$@"; do
    if [[ "$option" == --photo ]]; then frames=1440; fi
    if [[ "$option" == --coaster ]]; then frames=2880; fi
    if [[ "$option" == --4k ]]; then size=3840x2160; fi
    if [[ "$option" == --liberty ]]; then frames=1440; fi
    if [[ "$option" == --portrait ]]; then portrait=1; fi
done
if [[ "$portrait" == 1 ]]; then
    size="${size#*x}x${size%x*}"
fi
make paibot-renderer >&2
./paibot-renderer --frames "$frames" "$@" | ffmpeg -v error -stats -nostdin -n \
    -f rawvideo -pixel_format bgra -video_size "$size" -framerate 60 -i pipe:0 \
    -vf 'scale=out_color_matrix=bt709:out_range=tv,format=yuv420p' \
    -c:v libx264 -preset veryfast -crf 15 -colorspace bt709 -color_primaries bt709 \
    -color_trc bt709 -movflags +faststart "$out"
