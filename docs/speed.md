# Speed

ZoneGuard needs at least 8 pictures per second to find falls reliably. The more
people are in view, the longer each picture takes.

## Measurements

> Measured with the earlier models, one of which recognised the actions. The current ones are in [models.md](models.md#speed).

Median milliseconds per picture, with everybody standing in view:

| People | Detector | Pose | Action | Total | Pictures per second | Before |
|---|---|---|---|---|---|---|
| 1 | 36 | 42 | 31 | 108 | 9.3 | 7.3 |
| 3 | 36 | 117 | 34 | 187 | 5.3 | 3.0 |
| 5 | 34 | 176 | 56 | 267 | 3.7 | 1.9 |

Measured on 4 virtual cores of an Intel Xeon at 2.1 GHz (cloud server, no graphics
card) with ONNX Runtime 1.17.1 and a 1280x720 video. A normal desktop computer has
not been measured. The detector was the public YOLO11n. The pose and action models had
random weights, which does not change their speed.

"Before" is the version that ran the pose model twice for everybody, once for the
detection and once for the position the tracker expected, and recognised the actions
one after the other.

**On this computer three people are still too many.** The app shows a warning when
the rate is too low. A faster processor or a graphics card helps most.

## Several cameras

Each camera has its own engine, and all share the processor. In a room where nobody is
and nothing moves, the detector only looks twice a second instead of at every picture
(`src/core/quiet_scene.h`). Any movement brings it back to full speed at once.

Pictures per second of each camera, with the current models:

| Cameras | Pictures per second | Without this saving |
|---|---|---|
| 1 empty room | 23 | 11 |
| 2 empty rooms | 23 | 8 |
| 4 empty rooms | 20 to 22 | 3 to 6 |
| 1 room with 1 person | 11 | 11 |
| 1 room with 3 people | 9 | 9 |
| 1 room with 3 people, 1 empty | just below 8, and 21 | not measured |
| 1 room with 3 people, 3 empty | **5** and 19 to 20 | not measured |
| 2 rooms with 1 person | **6 to 7** | not measured |

Measured once for 7 seconds each on 4 virtual cores, with complete engines playing 1280x720
videos at 25 pictures per second. Bold is clearly below the 8 that are needed. Each engine needs
about 250 MB of memory.

**No fall is missed because of it**, as far as tested: 43 recorded falls, each put after 4
seconds of the same room without anybody, with the person appearing 2.5 seconds before the
alert. All 43 were found, 42 without the saving, on average equally fast. A camera that
moves, flickering light, a television or a tree in the window keep the detector at full
speed, which is safe but saves nothing.

## Measure your computer

```bash
cd desktop
ZONEGUARD_LOG=1 ZONEGUARD_SPEED=1 npm start
```

This prints the milliseconds of each step for every picture.

## Use an NVIDIA graphics card

Not tested on a real graphics card yet, only that the app falls back to the CPU.

1. Install CUDA 11.8 and cuDNN 8.
2. Unpack `onnxruntime-linux-x64-gpu-1.17.1.tgz` from the
   [ONNX Runtime releases](https://github.com/microsoft/onnxruntime/releases/tag/v1.17.1).
3. Build with it, in a new folder:

   ```bash
   cmake -S . -B build-gpu -DONNXRUNTIME_ROOT=/path/to/onnxruntime-linux-x64-gpu-1.17.1
   cmake --build build-gpu -j
   cd desktop
   ZONEGUARD_ENGINE=../build-gpu/zoneguard-engine ZONEGUARD_DEVICE=cuda npm start
   ```

If the card can't be used, the log says "No graphics card" with the reason, and the
CPU is used. The installer only contains the CPU version.

## Tried, not used yet

- **Smaller numbers in the pose model** (INT8): 22 instead of 43 ms for one person, 70
  instead of 190 ms for five. It can cost accuracy, which can only be checked with
  the real model and labelled video.
- **OpenVINO** through ONNX Runtime 1.17.1: it could not load the exported models.
- **A newer ONNX Runtime** (1.32): no clear gain.
