#!/bin/sh
# Local alternative to Docker; preparation and rendering happen only on invocation.
set -eu
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd -P)
CACHE=$(realpath -m -- "${VIDEO_CACHE_DIR:-/home/omega24/.cache/shale-video}")
MODE=${1:-high}
case "$MODE" in
    high|low|preview) ;;
    *) echo "usage: sh $0 [preview|low|high]" >&2; exit 2 ;;
esac
case "$HERE" in
    /data/*) ;;
    *) echo "Video directory must resolve under /data; resolved to: $HERE" >&2; exit 1 ;;
esac
case "$CACHE" in
    /data/*) ;;
    *) echo "VIDEO_CACHE_DIR must resolve under /data; resolved to: $CACHE" >&2; exit 1 ;;
esac
for tool in python3 pkg-config ffmpeg ffprobe espeak-ng curl sha256sum; do
    command -v "$tool" >/dev/null || { echo "Missing prerequisite: $tool" >&2; exit 1; }
done
pkg-config --exists cairo pangocairo || {
    echo 'Install Cairo and Pango development packages before rendering.' >&2
    exit 1
}

mkdir -p "$CACHE"
SCRATCH=$(mktemp -d "$CACHE/render.XXXXXX")
trap 'rm -rf -- "$SCRATCH"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
export TMPDIR="$SCRATCH"
export PIP_CACHE_DIR="$CACHE/pip"
export XDG_CACHE_HOME="$CACHE/xdg"
export PYTHONPYCACHEPREFIX="$CACHE/pycache"
VENV="$CACHE/venv"
if [ ! -x "$VENV/bin/python" ]; then
    python3 -m venv "$VENV"
fi
# Manim 0.22 supports newer Python versions; the Docker route uses 0.19.
"$VENV/bin/python" -m pip install 'manim==0.22.0' 'kokoro-onnx==0.4.7' 'soundfile==0.12.1' 'numpy<3'

cd "$HERE"
if [ "$MODE" = preview ]; then
    SILENT_PREVIEW=1 "$VENV/bin/manim" -ql --media_dir "$HERE/media" explainer.py Explainer
    echo "Silent preview: $HERE/media/videos/explainer/480p15/Explainer.mp4"
    exit 0
fi

MODELS="$CACHE/models"
mkdir -p "$MODELS"
BASE=https://github.com/thewh1teagle/kokoro-onnx/releases/download/model-files-v1.0
download_model() {
    filename=$1
    digest=$2
    if ! printf '%s  %s\n' "$digest" "$MODELS/$filename" | sha256sum -c - >/dev/null 2>&1; then
        curl -fL --retry 3 -o "$SCRATCH/$filename" "$BASE/$filename"
        printf '%s  %s\n' "$digest" "$SCRATCH/$filename" | sha256sum -c -
        mv "$SCRATCH/$filename" "$MODELS/$filename"
    fi
}
download_model kokoro-v1.0.onnx 7d5df8ecf7d4b1878015a32686053fd0eebe2bc377234608764cc0ef3636a6c5
download_model voices-v1.0.bin bca610b8308e8d99f32e6fe4197e7ec01679264efed0cac9140fe9c29f1fbf7d

# Locate the system espeak library and matching data, avoiding the loader wheel's
# mismatched bundled files. Override both paths for nonstandard installations.
ESPEAK_LIBRARY=${ESPEAK_LIBRARY:-}
ESPEAK_DATA=${ESPEAK_DATA:-}
if [ -z "$ESPEAK_LIBRARY" ]; then
    for candidate in /usr/lib/libespeak-ng.so.1 /usr/lib/*/libespeak-ng.so.1 /usr/local/lib/libespeak-ng.so.1; do
        if [ -f "$candidate" ]; then ESPEAK_LIBRARY=$candidate; break; fi
    done
fi
if [ -z "$ESPEAK_DATA" ]; then
    for candidate in /usr/share/espeak-ng-data /usr/lib/espeak-ng-data /usr/lib/*/espeak-ng-data; do
        if [ -f "$candidate/phontab" ]; then ESPEAK_DATA=$candidate; break; fi
    done
fi
if [ ! -f "$ESPEAK_LIBRARY" ] || [ ! -f "$ESPEAK_DATA/phontab" ]; then
    echo 'Set ESPEAK_LIBRARY to libespeak-ng.so.1 and ESPEAK_DATA to its matching espeak-ng-data directory.' >&2
    exit 1
fi
"$VENV/bin/python" tts.py --script narration.py --out audio --model-dir "$MODELS" \
    --espeak-lib "$ESPEAK_LIBRARY" --espeak-data "$ESPEAK_DATA" \
    --voice "${VOICE:-af_heart}" --speed "${SPEED:-1.0}"
"$VENV/bin/python" check_audio.py --script narration.py --audio audio
if [ "$MODE" = low ]; then
    REQUIRE_NARRATION=1 "$VENV/bin/manim" -ql --media_dir "$HERE/media" explainer.py Explainer
    RES=480p15
else
    REQUIRE_NARRATION=1 "$VENV/bin/manim" -qh --frame_rate 30 --media_dir "$HERE/media" explainer.py Explainer
    RES=1080p30
fi
ffmpeg -y -v error -i "media/videos/explainer/$RES/Explainer.mp4" -i explainer.srt \
    -map 0:v:0 -map 0:a:0 -map 1:0 -c copy -c:s mov_text \
    -metadata:s:s:0 language=eng -movflags +faststart "shale-walkthrough-$MODE.mp4"
ffprobe -v error -show_entries stream=codec_type,codec_name,width,height \
    -show_entries format=duration -of json "shale-walkthrough-$MODE.mp4"
echo "Wrote $HERE/shale-walkthrough-$MODE.mp4"
