# Third-party parts and their licences

ZoneGuard's own code is under [Apache-2.0](LICENSE). It builds on work by others with
**other terms**, and some of them are stricter. This list was checked on 30 December 2026.
It is not legal advice.

## In short

| Use | Allowed? |
|---|---|
| Non-commercial research on your own | Nothing found that forbids it |
| Any other private use, for example watching over a relative | Not clear, because of the training data of the pose model and point 3 |
| Publishing the trained models | Not before the open points below are solved |
| Selling ZoneGuard, or using it in a business | **Not with the current pose model** before point 1 is solved, and the code ported from the original project needs its author's permission |

## Open points

1. **Pose model: RTMPose.** Code and model come from MMPose under Apache-2.0. This model
   learned from seven public datasets whose terms could not all be confirmed. One of them,
   Halpe, states no licence, and such datasets are often meant for research only. Whether
   that also limits a trained model is not settled. A model trained on data with clear
   terms would avoid the question.
2. **Earlier person detector: Ultralytics YOLO11.** AGPL-3.0, or a paid licence. The app no
   longer uses it. Its weights were in this repository until December 2026 and are still
   in its history; the training and export scripts in `tools/export` still need Ultralytics.
3. **Original project: no licence.** The app no longer needs its fall model, but still has
   code from it. `Human-Falling-Detect-Tracks` does not state one. Without a
   licence, nobody but its author may copy or change it. This concerns the parts
   ported from it and its trained action model.
4. **Training videos: Le2i.** The action model learned from this dataset. Its terms
   could not be confirmed; copies of it on the internet state different ones.
5. **History of this repository.** Besides those weights, it still holds the first person
   detector, `assets/demo.gif`, a real video of unknown origin, the earlier pose
   code from the original project, and the earlier tracking code, which came from [Deep SORT](https://github.com/nwojke/deep_sort) (GPL-3.0). All
   were removed from the current version. The new tracking code (`tracker.*`,
   `box_motion.*` and `pairing.*` in `src/core`) was designed and written anew, but not by
   somebody who had never seen the old code.

### Ways to solve them

- **Ask** the author of the original project for a licence.
- **Replace** the pose model with one trained on data that allows every use, and
  write the remaining ported code anew.

## Models and training data

| Part | Made with | Licence |
|---|---|---|
| Person detector (`detector.onnx`), downloaded by `tools/get_models.py` | [YOLOX-tiny](https://github.com/Megvii-BaseDetection/YOLOX), trained on COCO | Apache-2.0, copyright (c) 2021-2022 Megvii Inc. |
| Pose (`pose.onnx`), downloaded by `tools/get_models.py` | [RTMPose-s](https://github.com/open-mmlab/mmpose/tree/main/projects/rtmpose) "body7", trained on AI Challenger, COCO, CrowdPose, MPII, sub-JHMDB, Halpe and PoseTrack18 | Apache-2.0, copyright OpenMMLab; see point 1 |
| Action (`action.onnx`) | [ST-GCN](https://github.com/yysijie/st-gcn), trained by the original project on Le2i | Code BSD-2-Clause, weights: none stated |
| [COCO](https://cocodataset.org) pictures and labels | Used for training, not included | Labels CC BY 4.0; each picture has its own terms on Flickr. From secondary sources |
| Le2i fall detection dataset | Used for training, not included | Not confirmed |
| [GMDCSA-24](https://github.com/ekramalam/GMDCSA24-A-Dataset-for-Human-Fall-Detection-in-Videos), videos of falls | Limits of the fall rules were chosen with it; not included | MIT, copyright (c) 2024 Ekram Alam |
| Models in `tests/data` | Made by `tests/make_test_models.py`, nothing learned | Apache-2.0, part of this project |

## Code that was ported to C++

| Files in `src/` | From | Licence |
|---|---|---|
| `core/action_recognizer.*` and parts of `core/pipeline.*`, `vision/frame_source.*` | [Human-Falling-Detect-Tracks](https://github.com/GajuuzZ/Human-Falling-Detect-Tracks), "the original project" | None stated |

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
