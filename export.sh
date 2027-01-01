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
for option in "$@"; do
    if [[ "$option" == --city-hq ]]; then exec bash city-hq/export.sh "$out" "$@"; fi
done
size=1920x1080
frames=600
portrait=0
hq=0
for option in "$@"; do
    if [[ "$option" == --hq ]]; then hq=1; fi
    if [[ "$option" == --photo ]]; then frames=1440; fi
    if [[ "$option" == --coaster ]]; then frames=2880; fi
    if [[ "$option" == --4k ]]; then size=3840x2160; fi
    if [[ "$option" == --liberty ]]; then frames=1440; fi
    if [[ "$option" == --portrait ]]; then portrait=1; fi
done
if [[ "$portrait" == 1 ]]; then
    size="${size#*x}x${size%x*}"
fi

frame_number() {
    [[ "$1" =~ ^0*([0-9]{1,10})$ ]] || return 1
    (( 10#${BASH_REMATCH[1]} <= 2147483647 )) || return 1
    printf '%s\n' "${BASH_REMATCH[1]}"
}

resume_line() {
    local line
    while IFS= read -r line || [[ -n "$line" ]]; do
        printf '%s\n' "$line" >&2
        if [[ "$line" == "hq: resume at frame "* ]]; then
            printf '%s\n' "${line#hq: resume at frame }"
        fi
    done
}

render_hq() {
    local frames=600 start=0 last=-1 failures=0 resume status value
    local args=()
    while (( $# )); do
        case "$1" in
            --frames|--start)
                if ! value=$(frame_number "${2-}"); then
                    echo "Invalid value for $1" >&2
                    return 1
                fi
                if [[ "$1" == --frames ]]; then
                    frames=$value
                else
                    start=$value
                fi
                shift 2
                ;;
            *)
                args+=("$1")
                shift
                ;;
        esac
    done
    if (( start >= frames )); then
        echo "--start must be less than --frames" >&2
        return 1
    fi

    # Keep ffmpeg's input open across attempts. Only diagnostics enter the pipe
    # inside the command substitution. Frame bytes go straight to descriptor 3.
    while true; do
        if resume=$(./paibot-renderer --frames "$frames" "${args[@]}" --start "$start" 2>&1 >&3 | resume_line); then
            return 0
        else
            status=$?
        fi
        if (( status != 3 )); then return "$status"; fi
        if ! resume=$(frame_number "$resume") || (( resume < start || resume >= frames )); then
            echo "Missing or invalid HQ resume frame" >&2
            return 1
        fi
        if (( resume != last )); then
            last=$resume
            failures=0
        fi
        failures=$((failures+1))
        if (( failures >= 3 )); then
            echo "GPU failed three times at frame $resume" >&2
            return 3
        fi
        start=$resume
    done
}

render() {
    if (( hq )); then
        render_hq "$@" 3>&1
    else
        ./paibot-renderer --frames "$frames" "$@"
    fi
}

make paibot-renderer >&2
render "$@" | ffmpeg -v error -stats -nostdin -n \
    -f rawvideo -pixel_format bgra -video_size "$size" -framerate 60 -i pipe:0 \
    -vf 'scale=out_color_matrix=bt709:out_range=tv,format=yuv420p' \
    -c:v libx264 -preset veryfast -crf 15 -colorspace bt709 -color_primaries bt709 \
    -color_trc bt709 -movflags +faststart "$out" || {
    status=$?
    echo "Export failed. File is incomplete: $out" >&2
    exit "$status"
}
