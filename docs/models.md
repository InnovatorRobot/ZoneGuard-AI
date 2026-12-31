# The models

| File | Model | Finds | Get it |
|---|---|---|---|
| `detector.onnx` | YOLOX-tiny | People | `python3 tools/get_models.py` |
| `pose.onnx` | RTMPose-s | 13 joints of each person | `python3 tools/get_models.py` |

Rules recognise falls from the joints, see [falls.md](falls.md).

Read [THIRD_PARTY.md](../THIRD_PARTY.md) before you use the models for anything but tests.

## People who lie down

YOLOX learned from everyday photos, where hardly anybody lies down. So ZoneGuard also
searches a copy of each picture that is turned to the side, left and right in turns
(`also_turned` in `models/onnx/detector.manifest.json`; 0 switches it off).

Measured on COCO val2017, on people at least a tenth of the picture high. "Turned" means
the whole photo was turned by 90 degrees, which only imitates somebody lying down.

| Model and size | Upright found | Turned found | Turned, with all turned copies |
|---|---|---|---|
| YOLOX-nano, 416 | 76 % | 20 % | not measured |
| **YOLOX-tiny, 416** | **81 %** | **28 %** | **about 81 %** |
| YOLOX-s, 640 | 84 % | 33 % | not measured |

First two rows: 1,421 people in 700 pictures. The last column and the last row: 730
people in the first 350 of them. Certainty 0.45, overlap limit 0.50.

The turned copies also bring more false boxes: from 65 to 161 in 350 pictures when all
are searched. The tracker hides those that do not last.

## Joints

RTMPose-s places the joints well for 97 % of 1,001 standing or sitting people and 85 % of
503 turned ones (object keypoint similarity over 0.5, with the true box). `min_person_score`
decides whether somebody the detector missed is still there. At 0.25, about 10 % of
background places count as a person, and about 10 % of turned people are lost.

## Speed

On 4 virtual cores of a cloud server, one picture takes about 87 ms to find people,
turned copy included, and 19 ms for the joints of two people on average.

## Other pose models that were tried

The training data of RTMPose has unclear terms, see [THIRD_PARTY.md](../THIRD_PARTY.md).
In December 2026 these were compared with it:

**RTMO-s, trained on COCO only**
([MMPose](https://github.com/open-mmlab/mmpose/tree/main/projects/rtmo), Apache-2.0). It finds
people and their joints in one step. That leaves COCO as the only data source, which the
person detector uses too; its photos each have their own terms on Flickr.

Falls to the floor in the videos of [falls.md](falls.md), 10 pictures per second, with
limits chosen without the person they are tested on:

| | Falls found | False alarms | Time per picture, 1 person |
|---|---|---|---|
| **YOLOX and RTMPose** (used now) | 59 of 66 | 7 of 81 | about 80 ms |
| RTMO, upright and turned copy of each picture | 59 of 66 | 6 of 81 | about 145 ms |
| RTMO, upright and turned in turns | 55 of 66 | 11 of 81 | about 110 ms, estimated |

- With 416x416 input. The time of RTMO hardly depends on the number of people; that of
  RTMPose grows by about 8 ms for each.
- On the computer used here (4 virtual cores), RTMO with both copies stays below the 8
  pictures per second that ZoneGuard needs. **On a faster one it is a way out of the
  question about the training data.**
- MMPose offers this version only as a PyTorch file, so it would have to be converted to
  ONNX and published by this project.

**BlazePose and MoveNet** (Google, Apache-2.0) were not measured. Their model cards say that
surveillance is out of scope, and the one of BlazePose also that it is not meant for
decisions about human life.

**The YOLO pose models of Ultralytics** need AGPL-3.0 or a paid licence.

## Not known yet

These are photos. Videos of falls in real homes are in [falls.md](falls.md); a camera near
the ceiling and the dark were not tested.
