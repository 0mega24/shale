#!/bin/sh
# Visual QA without watching the whole video.
#   qa_frames.sh VIDEO OUTDIR [EVERY_SECONDS]      -> contact sheets (5x5 tiles)
#   qa_frames.sh VIDEO OUTDIR --at 12.5 340 610    -> single frames at given times
# Then Read the PNGs: look for overlapping text, clipped labels at the frame
# edge, captions colliding with diagrams, and visuals that don't match the cue.
set -eu
VIDEO=$1; OUT=$2; shift 2
mkdir -p "$OUT"
if [ "${1:-}" = "--at" ]; then
    shift
    for t in "$@"; do
        ffmpeg -y -v error -ss "$t" -i "$VIDEO" -frames:v 1 -vf scale=800:-1 "$OUT/at-$t.png"
    done
else
    EVERY=${1:-15}
    ffmpeg -y -v error -i "$VIDEO" -vf "fps=1/$EVERY,scale=480:-1,tile=5x5" "$OUT/sheet%02d.png"
fi
# Long silences mean an animation overran its narration (or a missing segment).
ffmpeg -v info -i "$VIDEO" -map 0:a -af silencedetect=noise=-40dB:d=3 -f null - 2>&1 \
    | grep silence_duration || echo "no silences >= 3 s"
ls "$OUT"
