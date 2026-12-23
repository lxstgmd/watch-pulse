# Watch Pulse

Lightweight, zero-input-lag heart rate HUD mod for **Geometry Dash 2.2081** (**Geode 5.11.2**, Windows).

No gameplay or input hooks — BPM polling runs on a dedicated background thread and passes data to the render thread via lock-free atomics.

## Features

- **In-game quick editor**: Click the red heart button in the pause menu to open the Watch Pulse popup, drag the HUD directly into place, adjust size/opacity/font/format, and test color zones live.
- **Pixel heart & GD fonts**: Custom crisp pixel heart sprite paired with built-in Geometry Dash fonts (`Public Pixel`, `Minecraft`, `Bitwise`, `Crafting Lesson`, `Pusab (GD Big)`, `FONT05`, `Chat Font`).
- **Color zones with smooth blending**:
  - `<= 70 BPM`: Blue (`#3DA5FF`)
  - `71–79 BPM`: Smooth blend from Blue to Green (toggleable via `Smooth Blend`)
  - `80–99 BPM`: Green (`#3CFF5E`)
  - `>= 100 BPM`: Red (`#FF3B3B`)
  - All thresholds and colors are customizable.
- **Heartbeat scale animation**: Subtle bounce synced to the current BPM tempo.
- **Flexible visibility**: Toggle independently in gameplay, main menu, level editor, or hide when no live data is received.
- **Two data sources**: Local file (`bpm.txt`) or local HTTP endpoint (Windows Winsock).

## Installation

1. Install [Geode](https://geode-sdk.org/) (`5.11.2` for Geometry Dash `2.2081` on Windows).
2. Download `doggie.watch-pulse.geode` from the latest GitHub Release (or build it yourself).
3. Copy `doggie.watch-pulse.geode` into your Geode mods folder:
   ```text
   C:\Program Files (x86)\Steam\steamapps\common\Geometry Dash\geode\mods\
   ```
4. Launch Geometry Dash.

## Configuration

Open the heart button in the pause menu for quick layout and preview controls, or open **Geode → Watch Pulse** settings (also accessible via the **Colors** button in the popup) for everything:

- **Display**: `Enable HUD`, `Show in Menus`, `Show in Editor`, `Hide When No Data`, `Font`, `Text Format` (`Heart + {bpm}`, `{bpm} + Heart`, `{bpm}`, `{bpm} BPM`, `HR {bpm}`, `BPM {bpm}`), `Heartbeat Scale Pulse`.
- **Position & Size**: `Anchor Corner` (`Top-Left`, `Top-Right`, `Bottom-Left`, `Bottom-Right`, `Top-Center`, `Bottom-Center`, `Custom (X/Y)`), `X/Y Offset / Position`, `Scale`, `Opacity`.
- **Heart Rate Color Zones**: `Smooth Blend (Blue -> Green)`, `Blue Zone Max BPM`, `Green Zone Min BPM`, `Red Zone Min BPM`, and custom hex colors for Blue, Green, Red, and No Data.
- **Data Source & Testing**: `Source Mode`, `BPM File Path`, `Local HTTP URL`, `Poll Interval (ms)`, `Stale Timeout (sec)`, `Preview BPM (0 = Off)`.

## Data Sources

Valid BPM values are integers in the range `20–360`. Both modes accept either a plain number (e.g. `95` or `95 BPM`) or JSON containing `"bpm"`, `"heart_rate"`, `"heartrate"`, or `"hr"` (e.g. `{"bpm": 95}`).

1. **File (`bpm.txt`)** *(default)*  
   Default path when `BPM File Path` is empty:
   ```text
   <Geometry Dash>\geode\config\doggie.watch-pulse\bpm.txt
   ```
2. **Local HTTP**  
   Default URL: `http://127.0.0.1:8765/bpm`

## Companion Tools

Located in `tools/` (and repo root):

### 1. Test without a watch (`tools/test_pulse.ps1`)

Cycle BPM values (`58..145`):
```powershell
powershell -ExecutionPolicy Bypass -File .\tools\test_pulse.ps1 -Demo
```

Write a single BPM value:
```powershell
powershell -ExecutionPolicy Bypass -File .\tools\test_pulse.ps1 -Bpm 115
```

### 2. Multi-mode feeder (`tools/pulse_feeder.py`)

- `demo` — cycles BPM `56..148` into `bpm.txt`.
- `http` — serves `GET /bpm` on `http://127.0.0.1:8765/bpm` from `bpm.txt`.
- `ocr` — captures a screen region (e.g. `scrcpy` or webcam window) and parses digits with Tesseract (`pip install mss pillow pytesseract`).

```powershell
python .\tools\pulse_feeder.py demo
python .\tools\pulse_feeder.py http --port 8765
```

### 3. Mi Fitness / Redmi Watch 5 Lite ADB Bridge (`tools/watch_pulse_bridge.ps1`)

Listens to `adb logcat` for `onReceiverMainWearData:WearSportData` events (e.g. while a workout is active in Mi Fitness on an Android phone connected via USB or Wireless Debugging/mDNS) and atomically writes `bpm.txt`.

`adb.exe` lookup order:
1. `-AdbPath <path>` parameter
2. `WATCH_PULSE_ADB` environment variable
3. Local gitignored file `tools/adb_path.txt` (single line with full path to `adb.exe`)
4. `adb` on your `PATH`

Run in console:
```powershell
powershell -ExecutionPolicy Bypass -File .\tools\watch_pulse_bridge.ps1
```

Or run silently in the background / stop it:
- Double-click `Start_Watch_Pulse_Hidden.vbs` to start hidden (single-instance mutex prevents duplicates).
- Double-click `Stop_Watch_Pulse.bat` to stop the background bridge.

## Building from Source

Requirements:
- Windows with MSVC (Visual Studio Build Tools / Visual Studio) and CMake `>= 3.21` (C++23)
- [Geode SDK](https://github.com/geode-sdk/geode) `5.11.2`

```powershell
$env:GEODE_SDK = "C:\path\to\geode-sdk"
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

The built package is written to `build/doggie.watch-pulse.geode`.

## License

Source code and companion scripts are released under the [MIT License](LICENSE).
