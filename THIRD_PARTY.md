# Third-party parts and their licences

ZoneGuard's own code is under [Apache-2.0](LICENSE). It builds on work by others with
**other terms**, and some of them are stricter. This list was checked on 25 December 2026.
It is not legal advice.

## In short

| Use | Allowed? |
|---|---|
| Non-commercial research on your own | This is what the strictest licence here, AlphaPose, clearly allows |
| Any other private use, for example watching over a relative | Not clear: AlphaPose's licence text only names research |
| Publishing the trained models | Not before the open points below are solved |
| Selling ZoneGuard, or using it in a business | **Not with the current models**, and the tracking code needs a solution as well |

## Open points

1. **Pose model: AlphaPose.** Its licence allows only non-commercial research, and neither
   passing it on nor selling it. Its README is milder and allows passing it on for
   non-commercial use. Commercial use needs an agreement with its authors. The
   original project keeps a copy of older AlphaPose code under MIT, but does not say which
   terms its trained weights have.
2. **Person detector: Ultralytics YOLO11.** AGPL-3.0, or a paid licence. Ultralytics
   says that this also covers models that you train yourself. Its weights were in
   this repository until December 2026 and are still in its history.
3. **Tracking code: Deep SORT, GPL-3.0.** `kalman_filter.*` and `tracker.*` in `src/core`
   were ported from the original project, whose files are mostly the same, line by line, as
   those of Deep SORT. If the C++ version counts as derived from them, a
   program that contains it can only be passed on under the GPL-3.0, not under
   Apache-2.0 alone.
4. **Original project: no licence.** `Human-Falling-Detect-Tracks` does not state one. Without a
   licence, nobody but its author may copy or change it. This concerns the parts
   ported from it and its trained action model.
5. **Training videos: Le2i.** The action model learned from this dataset. Its terms
   could not be confirmed; copies of it on the internet state different ones.
6. **History of this repository.** Besides those weights, it still holds the first person
   detector and `assets/demo.gif`, a real video of unknown origin. All three were removed
   from the current version.

### Ways to solve them

- **Ask**: the author of the original project for a licence, AlphaPose and Ultralytics for
  commercial terms.
- **Replace**: YOLOX and MMPose (RTMPose) have Apache-2.0 code. The terms of their trained
  weights and training data must be checked as well. The action model then has to
  be trained again on data that allows it, and the tracking code written anew without
  Deep SORT.
- **Change the licence** of ZoneGuard to AGPL-3.0. This fits points 2 and 3, but not 1, 4 and 5.

## Models and training data

| Part | Made with | Licence |
|---|---|---|
| Person detector (`detector.onnx`) | [Ultralytics YOLO11n](https://github.com/ultralytics/ultralytics), trained on COCO | AGPL-3.0 or paid |
| First person detector (`models/onnx/old/detector.onnx`) | Tiny-YOLOv3 weights of the original project | None stated. Its Python code largely matches [PyTorch-YOLOv3](https://github.com/eriklindernoren/PyTorch-YOLOv3) (GPL-3.0) |
| Pose (`pose.onnx`) | [AlphaPose](https://github.com/MVIG-SJTU/AlphaPose) FastPose, weights from the original project | Non-commercial research only |
| Action (`action.onnx`) | [ST-GCN](https://github.com/yysijie/st-gcn), trained by the original project on Le2i | Code BSD-2-Clause, weights: none stated |
| [COCO](https://cocodataset.org) pictures and labels | Used for training, not included | Labels CC BY 4.0; each picture has its own terms on Flickr. From secondary sources |
| Le2i fall detection dataset | Used for training, not included | Not confirmed |
| Models in `tests/data` | Made by `tests/make_test_models.py`, nothing learned | Apache-2.0, part of this project |

## Code that was ported to C++

| Files in `src/` | From | Licence |
|---|---|---|
| `core/kalman_filter.*`, `core/tracker.*` | Original project, `Track/`, which comes from [Deep SORT](https://github.com/nwojke/deep_sort) | GPL-3.0 |
| `core/pose_estimator.*` | Original project, `SPPE/`, a copy of [AlphaPose](https://github.com/Amanbhandula/AlphaPose) | MIT, copyright (c) 2018 Jeff-sjtu |
| `core/action_recognizer.*` and parts of `core/pipeline.*`, `core/detector.*`, `vision/frame_source.*` | [Human-Falling-Detect-Tracks](https://github.com/GajuuzZ/Human-Falling-Detect-Tracks), "the original project" | None stated |

## Libraries

| Library | Used for | Licence | In the installer |
|---|---|---|---|
| [ONNX Runtime](https://github.com/microsoft/onnxruntime) 1.17.1 | Runs the models | MIT | Yes, with its notices |
| [Electron](https://github.com/electron/electron) | New app | MIT; Chromium and FFmpeg inside it have their own | Yes, with their notices |
| [React](https://github.com/facebook/react) | New app | MIT | Yes |
| [Lucide](https://github.com/lucide-icons/lucide) | Icons | ISC, some MIT | Yes |
| [Figtree](https://github.com/erikdkennedy/figtree) | Font | OFL-1.1 | Yes |
| [OpenCV](https://github.com/opencv/opencv) 4 | Pictures and video | Apache-2.0 | No, comes from Ubuntu |
| [FFmpeg](https://ffmpeg.org), through OpenCV | Reads video | LGPL or GPL, depending on how it was built | No, comes from Ubuntu |
| [Qt](https://www.qt.io) 5 or 6 | Engine and Qt app | LGPL-3.0 or paid, loaded as a separate library | No, comes from Ubuntu |
| [GoogleTest](https://github.com/google/googletest) | Tests only | BSD-3-Clause | No |

Putting Qt, OpenCV or FFmpeg into a package yourself brings duties of its own, such as
adding their licence texts. The tools that only build or test the new app are listed in
`desktop/package-lock.json`; those for exporting models in `tools/export/requirements.txt`.

Alerts on a phone use an [ntfy](https://github.com/binwiederhier/ntfy) server over the
internet; none of its code is included.

## Pictures and sound

| File | Source |
|---|---|
| `assets/alarm.wav` | Made by `tools/make_alarm.py` |
| `assets/demo-app.*`, `desktop/test/app/room.jpg` | Drawn for this project, no real people |
| `desktop/resources/*` | Made by `desktop/tools/make-icons.mjs` |

## Notice for the code ported from `SPPE/`

```
MIT License

Copyright (c) 2018 Jeff-sjtu

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.```
