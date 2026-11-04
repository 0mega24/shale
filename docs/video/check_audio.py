"""QA for generated narration you cannot listen to.

    python check_audio.py --script narration.py --audio audio

Flags segments whose speaking rate or loudness is far from the median. A garbled
or truncated TTS output usually shows up as an outlier rate (too few seconds for
its words) or near-silent RMS. Clipping shows as peak >= 0.99.
"""

import argparse
import importlib.util
import json
from pathlib import Path

import numpy as np
import soundfile as sf


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--script", type=Path, default=Path("narration.py"))
    parser.add_argument("--audio", type=Path, default=Path("audio"))
    args = parser.parse_args()
    spec = importlib.util.spec_from_file_location("narration", args.script)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    spoken = getattr(module, "spoken", lambda t: t)
    durations = json.loads((args.audio / "durations.json").read_text())

    rows = []
    for key, text in module.SEGMENTS:
        audio, _ = sf.read(args.audio / f"{key}.wav")
        seconds = durations[key]["seconds"]
        rows.append((key, len(spoken(text).split()) / seconds, seconds,
                     float(np.sqrt((audio ** 2).mean())), float(np.abs(audio).max())))
    rate = float(np.median([r[1] for r in rows]))
    rms = float(np.median([r[3] for r in rows]))
    print(f"median {rate:.2f} words/s ({rate * 60:.0f} wpm), median rms {rms:.3f}, "
          f"total {sum(r[2] for r in rows) / 60:.1f} min")
    flagged = 0
    for key, r, seconds, level, peak in rows:
        problems = []
        if not 0.65 * rate <= r <= 1.4 * rate:
            problems.append(f"rate {r:.2f} w/s")
        if level < 0.4 * rms:
            problems.append(f"quiet rms {level:.3f}")
        if peak >= 0.99:
            problems.append(f"clipping peak {peak:.2f}")
        if problems:
            flagged += 1
            print(f"  CHECK {key}: {', '.join(problems)} ({seconds:.1f}s)")
    print("no outliers" if not flagged else f"{flagged} segment(s) to listen to")


if __name__ == "__main__":
    main()
