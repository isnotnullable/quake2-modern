# Subtitles

Makes the subtitles for **Options > interface > subtitles** (`cl_subtitles 1`)
from your own game files, on your own PC. It transcribes what is said and
nothing more: the spoken sounds (announcements, radio, prisoners, the Makron)
and the cinematics. Nothing is uploaded and nothing is stored in this
repository.

    pip install faster-whisper
    py tools\subtitles\make_subtitles.py G:\Games\Quake2

It writes `baseq2\subtitles\sounds.txt` (a sound's path, then its line) and
`baseq2\subtitles\video\<name>.srt` for each cinematic in `baseq2\video`
(needs ffmpeg on PATH; `--no-video` skips them). `--model medium.en` is
slower and more accurate than the default `small.en`. Check and correct
the text by hand if you like: both are plain text files, and
`subtitles_reload` in the console reads them again.

In the game a spoken sound shows its line above the status bar while it
plays, when you can hear it; a cinematic shows its lines at the bottom.
Subtitles are a Modern option: off by default and off in Pure Q2.
