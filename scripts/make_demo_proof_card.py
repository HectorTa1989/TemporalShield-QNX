"""Render a video end card from authentic native guest proof output."""

from html import escape
from pathlib import Path


ROOT = Path(__file__).resolve().parent.parent
proof = (ROOT / "evidence/native-proof.txt").read_text(encoding="utf-8").strip()
html = f"""<!doctype html><html lang="en"><meta charset="utf-8">
<title>TemporalShield · native QNX proof</title>
<style>
  *{{box-sizing:border-box}} body{{margin:0;background:#0c1112;color:#e9f4ef;
  font:20px/1.5 'Segoe UI',Arial,sans-serif;min-height:100vh;display:grid;place-items:center}}
  main{{width:min(1340px,90vw);padding:58px 70px;border:1px solid #315d50;
  border-radius:22px;background:#141f20;box-shadow:0 28px 90px #0008}}
  .tag{{color:#75dec0;text-transform:uppercase;letter-spacing:.2em;font-size:16px;font-weight:700}}
  h1{{font-size:56px;line-height:1.12;margin:18px 0 16px}}
  p{{color:#a9c0b7;margin:0 0 32px}}
  pre{{white-space:pre-wrap;background:#081012;border:1px solid #315d50;
  color:#b4f7d9;border-radius:14px;padding:34px;font:22px/1.8 Consolas,monospace}}
  footer{{display:flex;justify-content:space-between;color:#95afa6;font-size:16px;margin-top:24px}}
</style><main>
<div class="tag">Live guest evidence</div>
<h1>Native QNX 8.0 proof</h1>
<p>Captured over SSH from the official QEMU Quick Start target image.</p>
<pre>{escape(proof)}</pre>
<footer><span>TemporalShield · Safety supervision research demonstrator</span>
<span>QEMU 8.2.2 · x86_64 · 4 vCPU</span></footer>
</main></html>"""
(ROOT / "evidence/proof-card.html").write_text(html, encoding="utf-8")
