"""Companion BPM feeder for the Watch Pulse Geode mod.

Supports three modes:
  1. demo  - cycles BPM 55..145 to verify colors and animation
  2. http  - serves GET /bpm from a live file or internal value (port 8765)
  3. ocr   - captures a tiny screen crop (e.g. scrcpy or webcam window) once/sec
             and writes the parsed BPM to bpm.txt (needs: pip install mss pillow pytesseract)
"""

from __future__ import annotations

import argparse
import os
import re
import time
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

DEFAULT_BPM_FILE = Path(
    r"C:\Program Files (x86)\Steam\steamapps\common\Geometry Dash\geode\config\doggie.watch-pulse\bpm.txt"
)


def write_bpm(path: Path, bpm: int) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(".tmp")
    tmp.write_text(str(bpm), encoding="ascii")
    os.replace(tmp, path)


def run_demo(out_file: Path, interval: float) -> None:
    values = [56, 63, 70, 75, 82, 91, 98, 105, 118, 134, 148, 125, 95, 76, 66]
    print(f"Demo mode -> {out_file} (Ctrl+C to stop)")
    i = 0
    while True:
        v = values[i % len(values)]
        write_bpm(out_file, v)
        print(f"BPM = {v}")
        i += 1
        time.sleep(interval)


def run_http(out_file: Path, port: int) -> None:
    class Handler(BaseHTTPRequestHandler):
        def do_GET(self) -> None:
            if self.path.split("?")[0] not in ("/", "/bpm"):
                self.send_response(404)
                self.end_headers()
                return
            text = out_file.read_text(encoding="ascii").strip() if out_file.exists() else "0"
            body = text.encode("ascii", errors="ignore")
            self.send_response(200)
            self.send_header("Content-Type", "text/plain")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, format: str, *args: object) -> None:
            pass

    print(f"Serving http://127.0.0.1:{port}/bpm from {out_file}")
    HTTPServer(("127.0.0.1", port), Handler).serve_forever()


def run_ocr(out_file: Path, left: int, top: int, width: int, height: int, interval: float) -> None:
    import mss  # type: ignore
    import pytesseract  # type: ignore
    from PIL import Image, ImageOps  # type: ignore

    region = {"left": left, "top": top, "width": width, "height": height}
    print(f"OCR mode region={region} interval={interval}s -> {out_file} (Ctrl+C to stop)")
    with mss.mss() as sct:
        while True:
            t0 = time.monotonic()
            shot = sct.grab(region)
            img = Image.frombytes("RGB", shot.size, shot.rgb)
            gray = ImageOps.grayscale(img)
            text = pytesseract.image_to_string(
                gray,
                config="--psm 7 -c tessedit_char_whitelist=0123456789",
            )
            match = re.search(r"\d{2,3}", text)
            if match:
                bpm = int(match.group(0))
                if 20 <= bpm <= 260:
                    write_bpm(out_file, bpm)
                    print(f"BPM = {bpm}")
            elapsed = time.monotonic() - t0
            time.sleep(max(0.05, interval - elapsed))


def main() -> None:
    parser = argparse.ArgumentParser(description="Watch Pulse BPM feeder")
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_demo = sub.add_parser("demo")
    p_demo.add_argument("--out", type=Path, default=DEFAULT_BPM_FILE)
    p_demo.add_argument("--interval", type=float, default=1.0)

    p_http = sub.add_parser("http")
    p_http.add_argument("--out", type=Path, default=DEFAULT_BPM_FILE)
    p_http.add_argument("--port", type=int, default=8765)

    p_ocr = sub.add_parser("ocr")
    p_ocr.add_argument("--out", type=Path, default=DEFAULT_BPM_FILE)
    p_ocr.add_argument("--left", type=int, required=True)
    p_ocr.add_argument("--top", type=int, required=True)
    p_ocr.add_argument("--width", type=int, required=True)
    p_ocr.add_argument("--height", type=int, required=True)
    p_ocr.add_argument("--interval", type=float, default=1.0)

    args = parser.parse_args()
    if args.cmd == "demo":
        run_demo(args.out, args.interval)
    elif args.cmd == "http":
        run_http(args.out, args.port)
    elif args.cmd == "ocr":
        run_ocr(args.out, args.left, args.top, args.width, args.height, args.interval)


if __name__ == "__main__":
    main()
