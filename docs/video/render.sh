#!/bin/sh
# Run manually. Builds/downloads images and models only when invoked.
set -eu
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd -P)
MANIM=manimcommunity/manim:v0.19.0
TTS=shale-narration-tts:local
MODE=${1:-high}
case "$MODE" in
    preview|low) ;;
    high) ;;
    *) echo "usage: sh $0 [preview|low|high]" >&2; exit 2 ;;
esac
command -v docker >/dev/null || { echo 'Docker is required.' >&2; exit 1; }

# Images/models can be large. Resolve symlinks for installations whose Docker
# root is relocated onto /data. Do not silently fill the root filesystem.
DOCKER_STORAGE=$(docker info --format '{{.DockerRootDir}}')
DOCKER_STORAGE=$(realpath "$DOCKER_STORAGE")
case "$DOCKER_STORAGE" in
    /data/*) ;;
    *) echo "Docker storage must be on /data; currently: $DOCKER_STORAGE" >&2; exit 1 ;;
esac
case "$HERE" in
    /data/*) ;;
    *) echo 'Keep this video directory on /data for render artifacts.' >&2; exit 1 ;;
esac

run() {
    docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp \
        -v "$HERE:/work" -w /work "$@"
}

if [ "$MODE" = preview ]; then
    # Always silent, even if an earlier narration cache exists.
    run -e SILENT_PREVIEW=1 "$MANIM" manim -ql --media_dir /work/media \
        explainer.py Explainer
    echo "Silent preview: $HERE/media/videos/explainer/480p15/Explainer.mp4"
    exit 0
fi

docker build -t "$TTS" -f "$HERE/Dockerfile.tts" "$HERE"
run "$TTS" --script narration.py --out audio --voice "${VOICE:-af_heart}" --speed "${SPEED:-1.0}"
run --entrypoint python "$TTS" check_audio.py --script narration.py --audio audio
if [ "$MODE" = low ]; then
    run -e REQUIRE_NARRATION=1 "$MANIM" manim -ql --media_dir /work/media explainer.py Explainer
    RES=480p15
else
    run -e REQUIRE_NARRATION=1 "$MANIM" manim -qh --frame_rate 30 \
        --media_dir /work/media explainer.py Explainer
    RES=1080p30
fi
run --entrypoint ffmpeg "$MANIM" -y -v error \
    -i "media/videos/explainer/$RES/Explainer.mp4" -i explainer.srt \
    -map 0:v:0 -map 0:a:0 -map 1:0 -c copy -c:s mov_text \
    -metadata:s:s:0 language=eng -movflags +faststart "shale-walkthrough-$MODE.mp4"
run --entrypoint ffprobe "$MANIM" -v error -show_entries stream=codec_type,codec_name,width,height \
    -show_entries format=duration -of json "shale-walkthrough-$MODE.mp4"
echo "Wrote $HERE/shale-walkthrough-$MODE.mp4"
echo 'Watch once for pronunciation; run the documented frame and silence QA.'
