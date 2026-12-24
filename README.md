# ZoneGuard-AI

Real-time **human fall detection** with **user-defined monitoring zones**, built
as a **C++ / Qt desktop application**. It builds on the deep-learning pipeline of
the original `Human-Falling-Detect-Tracks` project (person detection → AlphaPose
skeleton → ST-GCN action recognition) ported to ONNX Runtime, and adds ROI-based
zone monitoring plus real-time notifications. The person detector has been
upgraded to a **fine-tuned YOLO11n** (rotation-augmented COCO persons) for more
robust detection of people at varied angles, including fallen bodies.

## Demo

![ZoneGuard-AI demo](assets/demo.gif)

## Pipeline

```
Camera / Video / RTSP
        │
        ▼
  Person detector  (YOLO11n one-class, fine-tuned)
        │
        ▼
  Pose estimator   (AlphaPose SPPE FastPose)  → 13 keypoints + neck
        │
        ▼
  Tracker          (Kalman + IoU, 30-frame buffer per person)
        │
        ▼
  Action recognizer (Two-Stream ST-GCN)        → 7 actions incl. "Fall Down"
        │
        ▼
  Fall confirmation (5 of the last 8 predictions)
        │
        ▼
  Zone check + Alerts + Qt overlay
```

## Project layout

```
ZoneGuard-AI/
├── CMakeLists.txt          # Qt6/Qt5 + OpenCV + ONNX Runtime build
├── src/
│   ├── main.cpp
│   ├── core/
│   │   ├── detector.*      # ONNX Runtime YOLO11n one-class person detector
│   │   ├── pose_estimator.* # ONNX Runtime AlphaPose SPPE FastPose stage
│   │   ├── kalman_filter.* # constant-velocity Kalman filter (xyah state)
│   │   ├── tracker.*       # Kalman + IoU matching-cascade tracker
│   │   ├── action_recognizer.* # Two-Stream ST-GCN action recognizer
│   │   ├── fall_filter.*  # confirms a fall over several predictions
│   │   ├── zone.*          # monitoring zones (ROI) + containment checks
│   │   ├── notification.*  # debounced alert dispatch (pluggable sinks)
│   │   ├── pipeline.*      # threaded processing pipeline
│   │   └── types.h         # shared detection types
│   ├── vision/
│   │   └── frame_source.*  # threaded camera/file/RTSP capture
│   └── ui/
│       ├── alert_notifier.* # alarm sound + desktop notification
│       ├── video_widget.*  # QPainter frame + overlay rendering
│       └── main_window.*   # controls + status bar
├── models/onnx/            # exported ONNX models + manifests
├── tools/export/
│   ├── new_models/         # YOLO11n detector: train + export to ONNX
│   └── old_models/         # original PyTorch → ONNX export scripts
```

## Build & run

Prerequisites:

- CMake >= 3.16
- C++17 compiler
- **Qt6 or Qt5** (Widgets)
- **OpenCV 4**
- **Qt Multimedia** (optional, plays the alarm sound; without it only the system
  beep is used). On Ubuntu: `qt6-multimedia-dev` or `qtmultimedia5-dev`

Notes:

- ONNX Runtime is fetched automatically by CMake unless `ONNXRUNTIME_ROOT` is set.
- Run commands from the repo root (`ZoneGuard-AI/`).

### 1) Configure

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
```

### 2) Build

```bash
cmake --build build -j
```

### 3) Run

```bash
./build/zoneguard
```

Enter a **source** in the toolbar:

- camera index: `0`
- local video file path
- stream URL: `rtsp://...` or `http://...`

Then press **Start**.

### Alerts and lost cameras

Alerts play an alarm sound and show a desktop notification. Use **Send test
alert** to check that you can hear and see them on your computer.

A camera or stream that stops or freezes is reopened automatically. While it is
down, a red banner says that nobody is being monitored, and after 30 seconds an
alert is raised.

### Fall confirmation

One prediction is not enough to alert. By default 5 of a person's last 8
predictions must be "Fall Down" or "Lying Down". The number of frames and the
minimum scores can be changed under **Settings**. Scores for real falls can be
very low (often 7-30 % in the demo clip), so raise the minimum with care.

### Zones

With no zones, the full frame is monitored. Once you draw a zone, only enabled
zones raise alerts. A fall inside overlapping zones is reported for each of them.

### Optional: override models directory at runtime

```bash
ZONEGUARD_MODELS_DIR=/absolute/path/to/models/onnx ./build/zoneguard
```

### Clean rebuild

```bash
rm -rf build
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

### Tests

```bash
cmake -S . -B build -DZONEGUARD_BUILD_TESTS=ON
cmake --build build -j
ctest --test-dir build --output-on-failure
```

The tests use tiny stand-in models from `tests/data`, so they need no real
weights. They check the logic, not detection accuracy. GoogleTest is downloaded
if it is not installed.

GitHub Actions runs these tests on every push with Qt 5 and Qt 6, plus memory and
thread checks, clang-tidy and Python lint (`.github/workflows/ci.yml`).

### Troubleshooting

- **"Fall detection is unavailable"**: the app needs `detector.onnx`, `pose.onnx`
  and `action.onnx`. They are not included in this repository yet (see issue #1);
  export them with the scripts in `tools/export`. Start stays disabled until all
  three load.

- If `cmake --build` fails, include the build directory explicitly:

```bash
cmake --build build -j
```

- Print recent build errors:

```bash
cmake --build build -j 2>&1 | tail -100
```
