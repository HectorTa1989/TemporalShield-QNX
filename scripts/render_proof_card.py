"""Render a closing frame from the QNX guest's saved proof output."""

from pathlib import Path
from PIL import Image, ImageDraw, ImageFont


ROOT = Path(__file__).resolve().parent.parent
EVIDENCE = ROOT / "evidence"
lines = (EVIDENCE / "native-proof.txt").read_text(encoding="utf-8-sig").strip().splitlines()
if len(lines) != 3:
    raise SystemExit("Expected uname, IPC proof, and policy proof lines")

image = Image.new("RGB", (1920, 1080), "#0b1112")
draw = ImageDraw.Draw(image)
font_dir = Path("C:/Windows/Fonts")
title = ImageFont.truetype(str(font_dir / "segoeuib.ttf"), 66)
sub = ImageFont.truetype(str(font_dir / "segoeui.ttf"), 30)
label = ImageFont.truetype(str(font_dir / "segoeuib.ttf"), 26)
mono = ImageFont.truetype(str(font_dir / "consola.ttf"), 27)

draw.rounded_rectangle((90, 90, 1830, 990), radius=26, fill="#152122", outline="#3f7867", width=3)
draw.text((155, 148), "TEMPORALSHIELD  /  LIVE GUEST EVIDENCE", font=label, fill="#72dec0")
draw.text((155, 210), "Native QNX 8.0.0 proof", font=title, fill="#ecf8f1")
draw.text((155, 310), "Captured over SSH from the official QEMU Quick Start target image", font=sub, fill="#a9c3b8")
draw.rounded_rectangle((150, 390, 1770, 820), radius=18, fill="#0a1516", outline="#345e52", width=2)

rows = [
    (425, "$ uname -a", lines[0]),
    (540, "$ ./qnx_ipc_proof", lines[1]),
    (655, "$ ./policy_tests", lines[2]),
]
for y, command, output in rows:
    draw.text((205, y), command, font=mono, fill="#76dab8")
    draw.text((205, y + 42), output, font=mono, fill="#e0eee7")

draw.text((155, 875), "QNX SDP 8.0  ·  QEMU 8.2.2  ·  x86_64  ·  4 virtual CPUs", font=sub, fill="#a9c3b8")
image.save(EVIDENCE / "proof-card.png")
