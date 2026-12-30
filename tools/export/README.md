# Export the original models

> **These models no longer fit the app.** It uses YOLOX and RTMPose, see
> [docs/models.md](../../docs/models.md), and rejects these older ones with a message.

These scripts turn two original PyTorch models into ONNX files:

| Script | Model | File | Input | Output |
|---|---|---|---|---|
| `export_detector.py` | YOLO11n, people only | `detector.onnx` | `image (1,3,384,384)` | `detections (1,N,6)` = cx,cy,w,h,obj,cls |
| `export_pose.py` | AlphaPose FastPose | `pose.onnx` | `crops (N,3,224,160)` | `heatmaps (N,17,56,40)` |

Run every command **from the root of this repository**, not from this folder.

## 1. Install (Python 3.12)

```bash
python3.12 -m venv .venv
source .venv/bin/activate
pip install -r tools/export/requirements.txt
```

## 2. Get the original project (pose)

Clone [Human-Falling-Detect-Tracks](https://github.com/GajuuzZ/Human-Falling-Detect-Tracks)
next to this repository. Its README links to the trained weights. Put them here:

- `Models/sppe/fast_res50_256x192.pth`

If it is somewhere else:

```bash
export ZONEGUARD_SOURCE_REPO=/path/to/Human-Falling-Detect-Tracks
```

## 3. Train the detector

Skip this if you already have a trained `best.pt`.

```bash
python -m tools.export.prepare_coco    # downloads about 20 GB
python -m tools.export.train_detector  # needs a graphics card
```

`prepare_coco` keeps only the labels of people. Without it, training silently skips
almost every picture of a person, because the other labels in it count as damaged.

The result is `runs/detect/zoneguard_person/weights/best.pt`. The export finds the
newest one by itself. To use another file:

```bash
export ZONEGUARD_YOLO_WEIGHTS=/path/to/best.pt
```

## 4. Export and check

```bash
python -m tools.export.export_all
python -m tools.export.verify_onnx
```

Or one at a time: `python -m tools.export.export_detector` or `export_pose`. The files appear in `models/onnx/`, each with a `*.manifest.json`
that describes it. Each `.onnx` file holds its own weights, so there is no
`detector.onnx.data` any more.

Every export compares PyTorch with ONNX Runtime 1.17, the version the app uses.

## Good to know

- **Pose** keeps the heatmaps `[0] + [5:]` (without eyes and ears), 13 joints.
- **`export_pose.py`** builds `FastPose` directly, because the original wrapper only
  works on a graphics card.
- **`old_detector.py`** exports the first detector (Tiny-YOLOv3) to `models/onnx/old/`.
  The app does not use it.
- The original weights and the training tools have their own licences, see issue #13.
