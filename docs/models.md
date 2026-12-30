# The models

| File | Model | Finds | Get it |
|---|---|---|---|
| `detector.onnx` | YOLOX-tiny | People | `python3 tools/get_models.py` |
| `pose.onnx` | RTMPose-s | 13 joints of each person | `python3 tools/get_models.py` |
| `action.onnx` | ST-GCN | Falls, from 1.2 seconds of poses | Not available ([#1](https://github.com/InnovatorRobot/ZoneGuard-AI/issues/1)) |

Without `action.onnx`, ZoneGuard finds and follows people but **does not recognise
falls**. Only no-entry zones, time limits and absence zones raise alerts. Both apps say so the whole time.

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

## Not known yet

How well this works in real rooms, with a camera near the ceiling, in the dark or with
real falls. These are photos, and no real camera or video was tested.
