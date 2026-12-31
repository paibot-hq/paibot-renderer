#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp export.sh "$tmp/"
cd "$tmp"
export PATH="$tmp:$PATH"
echo 'paibot-renderer:' > Makefile

cat > ffmpeg <<'EOF'
#!/bin/bash
set -eu
echo ffmpeg >> encoders
cat > "${!#}"
if [[ "$scenario" == encoder ]]; then exit 1; fi
EOF

cat > paibot-renderer <<'EOF'
#!/bin/bash
set -eu
start=0
while (( $# )); do
    case "$1" in
        --frames) frames=$2; shift 2 ;;
        --start) start=$2; shift 2 ;;
        --hq) shift ;;
        *) exit 2 ;;
    esac
done
echo "$start" >> attempts
attempt=$(wc -l < attempts)
if (( attempt > 6 )); then exit 2; fi
echo "Rendering from $start" >&2
stop=$frames
case "$scenario" in
    once|offset) if (( attempt == 1 )); then stop=3; fi ;;
    progress) if (( attempt <= 4 )); then stop=$((attempt)); fi ;;
    stuck) stop=2 ;;
    fatal|legacy) echo "hq: resume at frame 1" >&2; exit 1 ;;
    missing) exit 3 ;;
    legacy_stall) echo "hq: resume at frame 1" >&2; exit 3 ;;
    invalid) echo "hq: resume at frame 2x" >&2; exit 3 ;;
    past) echo "hq: resume at frame $frames" >&2; exit 3 ;;
    backwards) echo "hq: resume at frame 0" >&2; exit 3 ;;
esac
for ((i=start; i<stop; ++i)); do
    printf 'frame %04d\000\377\n' "$i"
done
if (( stop < frames )); then
    echo "hq: resume at frame $stop" >&2
    exit 3
fi
EOF
chmod +x paibot-renderer ffmpeg

check() {
    export scenario=$1
    local expected=$2 starts=$3 status=0
    shift 3
    : > attempts
    : > encoders
    /bin/bash export.sh "$scenario.mp4" "$@" 2> "$scenario.log" || status=$?
    if [[ $(cat encoders) != ffmpeg || $(paste -sd, attempts) != "$starts" ]]; then
        echo "Unexpected process count or start frames for $scenario" >&2
        cat attempts encoders "$scenario.log" >&2
        exit 1
    fi
    if [[ "$expected" == success ]]; then
        [[ "$status" == 0 ]]
        cmp expected "$scenario.mp4"
    else
        [[ "$status" != 0 ]]
        grep -qi incomplete "$scenario.log"
    fi
}

reference() {
    local i
    for ((i=$1; i<$2; ++i)); do
        printf 'frame %04d\000\377\n' "$i"
    done > expected
}

reference 0 7
check clean success 0 --hq --frames 7
check once success 0,3 --frames 7 --hq
grep -q '^hq: resume at frame 3$' once.log
check progress success 0,1,2,3,4 --hq --frames 7
check stuck failure 0,2,2 --hq --frames 7
check fatal failure 0 --hq --frames 7
check missing failure 0 --hq --frames 7
check invalid failure 0 --hq --frames 7
check past failure 0 --hq --frames 7
check backwards failure 2 --hq --frames 7 --start 2
check encoder failure 0 --hq --frames 7
check legacy failure 0 --frames 7
check legacy_stall failure 0 --frames 7
check standard success 0 --frames 7
reference 2 7
check offset success 2,3 --start 2 --hq --frames 7
reference 0 600
check default success 0 --hq
if /bin/bash export.sh default.mp4 --hq 2> existing.log; then exit 1; fi
cmp expected default.mp4
echo "Export resume tests passed"
