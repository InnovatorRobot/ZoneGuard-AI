# The models

| File | Model | Finds | Get it |
|---|---|---|---|
| `detector.onnx` | YOLOX-s, 512x512 | People | `python3 tools/get_models.py` |
| `pose.onnx` | RTMPose-s | 13 joints of each person | `python3 tools/get_models.py` |

Rules recognise falls from the joints, see [falls.md](falls.md).

Read [THIRD_PARTY.md](../THIRD_PARTY.md) before you use the models for anything but tests.

The official file of YOLOX-s is made for pictures of 640x640. `tools/get_models.py` changes it
to 512x512, which takes a third less time.

## People who lie down

YOLOX learned from everyday photos, where hardly anybody lies down. So ZoneGuard also
searches pictures that are turned to the side (`also_turned` in
`models/onnx/detector.manifest.json`; 0 switches it off). To save time each picture is
searched from **one side only**: the one that showed somebody last, and every fourth time
another. While nobody is found, all sides take turns.

RTMPose has the same weakness. When it cannot recognise somebody, ZoneGuard shows it the
person turned to the left and to the right, and takes the best answer.

## Why YOLOX-s, and one side at a time

Measured with the whole pipeline on the 160 videos of [falls.md](falls.md), 10 pictures per
second. Nearly all show exactly one person the whole time:

| | Before: YOLOX-tiny, 416, upright and one turned side | Now |
|---|---|---|
| Nobody seen | 5.6 % of the pictures | **4.5 %** |
| Nobody seen, in the videos with falls | 9.3 % | **6.3 %** |
| More people seen than there are | 9.2 % | **0.8 %** |
| Falls to the floor found | 61 of 66 | **63 of 66** |
| Falls onto a bed found | 6 of 13 | 6 of 13 |
| False fall alarms | 3 of 81 | **2 of 81** |

The choice was made with a quarter of these videos. On the other three quarters, more people
than there are were seen in 8.8 % of the pictures before, and in 0.9 % with a version that
differs only in when unclear poses are looked at again.

What is certain and what is not is treated differently: below 0.45 (`sure_thres`) a find is
doubtful. It can continue a known person, but not start a new one, unless the pose is clear.
Below 0.2 (`conf_thres`) nothing is reported.

Single pictures of the same videos (399), without following anybody:

| Detector | Person found, upright and one turned side | Something else taken for a person |
|---|---|---|
| YOLOX-tiny, 416 | 83 % | 6.3 % |
| YOLOX-s, 416 | 84 % | 1.3 % |
| **YOLOX-s, 512** | **88 %** | **1.0 %** |

## Joints

RTMPose-s places the joints well for 97 % of 1,001 standing or sitting people and 85 % of
503 turned ones (object keypoint similarity over 0.5, with the true box). `min_person_score`
decides whether somebody the detector missed is still there. At 0.25, about 10 % of
background places count as a person, and about 10 % of turned people are lost.

## Speed

On 4 virtual cores of a cloud server, one look of the detector takes about 66 ms, and the
joints about 8 ms for each person.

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
