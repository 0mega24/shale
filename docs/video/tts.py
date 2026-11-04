"""Kokoro-82M (ONNX) narration: one WAV per segment plus durations.json.

    python tts.py --script narration.py --out audio --model-dir MODELS \
        [--espeak-lib LIB] [--espeak-data DIR] [--voice af_heart] [--speed 1.0]

narration.py must define SEGMENTS = [(key, text), ...] and may define
spoken(text) -> str for pronunciation fixes. Segments are cached by a hash of
(voice, speed, spoken text), so editing one line regenerates only that line.

MODELS holds kokoro-v1.0.onnx and voices-v1.0.bin from
https://github.com/thewh1teagle/kokoro-onnx/releases/tag/model-files-v1.0
"""

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path

import soundfile as sf
from kokoro_onnx import EspeakConfig, Kokoro


def load_script(path):
    spec = importlib.util.spec_from_file_location("narration", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module.SEGMENTS, getattr(module, "spoken", lambda text: text)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--script", type=Path, default=Path("narration.py"))
    parser.add_argument("--out", type=Path, default=Path("audio"))
    parser.add_argument("--model-dir", required=True, type=Path)
    parser.add_argument("--espeak-lib", type=Path)
    parser.add_argument("--espeak-data", type=Path, help="espeak-ng-data dir matching --espeak-lib")
    parser.add_argument("--voice", default="af_heart")
    parser.add_argument("--speed", type=float, default=1.0)
    parser.add_argument("--lang", default="en-us")
    args = parser.parse_args()

    segments, spoken = load_script(args.script)
    kokoro = Kokoro(
        str(args.model_dir / "kokoro-v1.0.onnx"),
        str(args.model_dir / "voices-v1.0.bin"),
        espeak_config=EspeakConfig(
            lib_path=str(args.espeak_lib) if args.espeak_lib else None,
            data_path=str(args.espeak_data) if args.espeak_data else None,
        ),
    )
    args.out.mkdir(parents=True, exist_ok=True)
    index_path = args.out / "durations.json"
    index = json.loads(index_path.read_text()) if index_path.exists() else {}
    fresh = {}
    for key, text in segments:
        said = spoken(text)
        digest = hashlib.sha256(f"{args.voice}|{args.speed}|{said}".encode()).hexdigest()[:16]
        wav = args.out / f"{key}.wav"
        old = index.get(key)
        if old and old.get("hash") == digest and wav.exists():
            fresh[key] = old
            continue
        audio, rate = kokoro.create(said, voice=args.voice, speed=args.speed, lang=args.lang)
        peak = float(abs(audio).max())
        if peak > 0.95:  # Kokoro occasionally peaks at full scale; avoid clipping
            audio = audio * (0.95 / peak)
        sf.write(wav, audio, rate)
        fresh[key] = {"hash": digest, "seconds": round(len(audio) / rate, 3)}
        print(f"{key:20} {fresh[key]['seconds']:6.2f}s", flush=True)
    index_path.write_text(json.dumps(fresh, indent=1))
    total = sum(entry["seconds"] for entry in fresh.values())
    print(f"{len(fresh)} segments, {total / 60:.1f} min of narration")


if __name__ == "__main__":
    main()
