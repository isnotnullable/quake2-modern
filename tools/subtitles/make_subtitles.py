#!/usr/bin/env python3
"""Make subtitles for Quake 2 from your own game files (cl_subtitles 1).

Transcribes what is said, nothing more: the spoken sounds (announcements,
radio, prisoners, the Makron) and the cinematics. Runs on your own PC with a
local speech-to-text model (faster-whisper); nothing is uploaded, and the
results stay in your game folder:

    baseq2/subtitles/sounds.txt          sound path, then the line
    baseq2/subtitles/video/<name>.srt    one SubRip file per cinematic

    py tools\\subtitles\\make_subtitles.py G:\\Games\\Quake2

Needs: Python 3.9+, `pip install faster-whisper`, and ffmpeg on PATH for the
cinematics (skipped without it). Use --model to pick a larger model
(default small.en) and --no-video to skip the cinematics.
"""
import argparse
import glob
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile

# the spoken sounds; anything else in the game is not speech
SPEECH = [
    r"^world/voice\d*\.wav$",
    r"^world/v_[a-z]+\d*\.wav$",
    r"^world/radio\d*\.wav$",
    r"^makron/voice\d*\.wav$",
    r"^insane/insane\d+\.wav$",
]


def pak_files(gamedir):
    """Yield (name, bytes) for every file in the pak files and loose files,
    later paks overriding earlier ones like the game does."""
    files = {}
    paks = sorted(glob.glob(os.path.join(gamedir, "pak*.pak")),
                  key=lambda p: int(re.sub(r"\D", "", os.path.basename(p)) or 0))
    for pak in paks:
        with open(pak, "rb") as f:
            ident, off, length = struct.unpack("<4sii", f.read(12))
            if ident != b"PACK":
                continue
            f.seek(off)
            entries = [struct.unpack("<56sii", f.read(64)) for _ in range(length // 64)]
            for raw, pos, size in entries:
                name = raw.split(b"\0")[0].decode("latin-1").lower()
                files[name] = (pak, pos, size)
    for root, _, names in os.walk(os.path.join(gamedir, "sound")):
        for n in names:
            full = os.path.join(root, n)
            rel = os.path.relpath(full, gamedir).replace("\\", "/").lower()
            files[rel] = (full, None, None)
    return files


def read(entry):
    path, pos, size = entry
    with open(path, "rb") as f:
        if pos is None:
            return f.read()
        f.seek(pos)
        return f.read(size)


def clean(text):
    text = " ".join(text.split())
    # what is said, nothing more: drop bracketed sound descriptions
    text = re.sub(r"[\[(][^\])]*[\])]", "", text).strip()
    return text


def srt_time(t):
    ms = int(round(t * 1000))
    h, ms = divmod(ms, 3600000)
    m, ms = divmod(ms, 60000)
    s, ms = divmod(ms, 1000)
    return f"{h:02d}:{m:02d}:{s:02d},{ms:03d}"


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("quake2", help="the game folder (holds baseq2)")
    ap.add_argument("--game", default="baseq2", help="game folder to read and write (default baseq2)")
    ap.add_argument("--model", default="small.en", help="faster-whisper model (default small.en)")
    ap.add_argument("--no-video", action="store_true", help="skip the cinematics")
    args = ap.parse_args()

    try:
        from faster_whisper import WhisperModel
    except ImportError:
        sys.exit("needs faster-whisper: pip install faster-whisper")

    gamedir = os.path.join(args.quake2, args.game)
    outdir = os.path.join(gamedir, "subtitles")
    os.makedirs(os.path.join(outdir, "video"), exist_ok=True)
    model = WhisperModel(args.model, device="auto", compute_type="default")
    tmp = tempfile.mkdtemp(prefix="q2subs-")

    def transcribe(path):
        segments, _ = model.transcribe(path, language="en", vad_filter=True,
                                       condition_on_previous_text=False)
        return [s for s in segments if s.no_speech_prob < 0.6 and clean(s.text)]

    # spoken sounds
    files = pak_files(gamedir)
    lines = ["// made by tools/subtitles from your own game files; not to be shared"]
    speech = [n for n in sorted(files) if n.startswith("sound/")
              and any(re.match(p, n[6:]) for p in SPEECH)]
    for name in speech:
        wav = os.path.join(tmp, "s.wav")
        with open(wav, "wb") as f:
            f.write(read(files[name]))
        text = clean(" ".join(s.text for s in transcribe(wav)))
        if text:
            lines.append(f"{name[6:]} {text}")
            print(f"{name[6:]}: {text}")
    with open(os.path.join(outdir, "sounds.txt"), "w", encoding="latin-1", errors="replace") as f:
        f.write("\n".join(lines) + "\n")
    print(f"{len(lines) - 1} spoken sounds -> {os.path.join(outdir, 'sounds.txt')}")

    # cinematics (the classic .cin files; the HD and AI videos share their timing)
    if args.no_video:
        return
    if not shutil.which("ffmpeg"):
        print("ffmpeg not found: cinematics skipped")
        return
    for cin in sorted(glob.glob(os.path.join(gamedir, "video", "*.cin"))):
        base = os.path.splitext(os.path.basename(cin))[0].lower()
        wav = os.path.join(tmp, base + ".wav")
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", cin, "-vn", "-ac", "1", "-ar", "16000", wav],
                       check=True)
        cues = []
        for s in transcribe(wav):
            cues.append(f"{len(cues) + 1}\n{srt_time(s.start)} --> {srt_time(s.end)}\n{clean(s.text)}\n")
        with open(os.path.join(outdir, "video", base + ".srt"), "w", encoding="latin-1", errors="replace") as f:
            f.write("\n".join(cues))
        print(f"{base}: {len(cues)} lines")
    shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    main()
