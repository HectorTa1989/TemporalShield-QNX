"""Assemble the captured live QNX clips with timed female narration."""

from pathlib import Path
import subprocess


ROOT = Path(__file__).resolve().parent.parent
EVIDENCE = ROOT / "evidence"
CLIPS = [EVIDENCE / "temporalshield-live-silent.mp4", EVIDENCE / "temporalshield-evidence-silent.mp4"]
CARD = EVIDENCE / "proof-card.png"
STARTS = [0, 13, 22, 45, 55, 69, 87, 111, 125, 146]
AUDIO = [EVIDENCE / "narration" / f"{n:02d}-{start:03d}s.mp3" for n, start in enumerate(STARTS, 1)]
OUTPUT = EVIDENCE / "temporalshield-demo.mp4"


def main():
    missing = [path for path in [*CLIPS, CARD, *AUDIO] if not path.is_file()]
    if missing:
        raise SystemExit("Missing capture files: " + ", ".join(map(str, missing)))
    command = ["ffmpeg", "-hide_banner", "-loglevel", "error", "-y"]
    for path in CLIPS:
        command += ["-i", str(path)]
    command += ["-loop", "1", "-framerate", "15", "-t", "16", "-i", str(CARD)]
    for path in AUDIO:
        command += ["-i", str(path)]
    filters = [
        "[0:v]scale=1848:1080:flags=lanczos,pad=1920:1080:36:0:color=black,setsar=1[v0]",
        "[1:v]scale=1848:1080:flags=lanczos,pad=1920:1080:36:0:color=black,setsar=1[v1]",
        "[2:v]setsar=1[v2]",
        "[v0][v1][v2]concat=n=3:v=1:a=0,fade=t=out:st=159:d=2[v]",
    ]
    for index, start in enumerate(STARTS):
        filters.append(f"[{index + 3}:a]adelay={start * 1000}:all=1[a{index}]")
    audio_inputs = "".join(f"[a{index}]" for index in range(len(AUDIO)))
    filters.append(f"{audio_inputs}amix=inputs={len(AUDIO)}:duration=longest:normalize=0,alimiter=limit=0.9[a]")
    command += [
        "-filter_complex", ";".join(filters),
        "-map", "[v]", "-map", "[a]",
        "-c:v", "libx264", "-preset", "medium", "-crf", "20", "-r", "15",
        "-pix_fmt", "yuv420p", "-c:a", "aac", "-b:a", "192k",
        "-movflags", "+faststart",
        "-metadata", "title=TemporalShield | Live QNX 8.0 QEMU Walkthrough",
        str(OUTPUT),
    ]
    subprocess.run(command, check=True)
    print(OUTPUT)


if __name__ == "__main__":
    main()
