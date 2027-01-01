# How the detector limits were chosen

> These numbers are from the earlier YOLO11n detector. For the current one see
> [models.md](models.md). It kept both limits, and uses less certain finds only for people it
> already follows.

The detector can draw several boxes around one person. `nms_thres` in
`models/onnx/detector.manifest.json` says how much two boxes may overlap before the weaker one is
dropped. Too low, and two people who stand close together become one.

## Measurement

- **Model:** the public YOLO11n, person class only. The detector of this project was
  fine-tuned from it, but its `detector.onnx` is not in the repository (issue #1), so
  **this still has to be repeated with the real model**.
- **Pictures:** the 2,693 pictures with people from COCO val2017, prepared like the app
  does (384×384 with black borders). Pictures with more than 10 people were left out
  of the counts.
- **Counted:** people at least a tenth of the picture high (4,538) and pairs of them
  that overlap by more than 20 % (385). A person counts as found when a box overlaps
  them by at least half.

| Certainty | Overlap limit | People found | Both people of a close pair | Extra boxes on one person | Other false boxes |
|---|---|---|---|---|---|
| 0.45 | 0.20, averaged (before) | 71.8 % | 12 % | 2 | 183 |
| 0.45 | 0.45 | 74.4 % | 42 % | 3 | 188 |
| **0.45** | **0.50** | **74.4 %** | **42 %** | **4** | **189** |
| 0.45 | 0.60 | 74.5 % | 43 % | 16 | 189 |
| 0.45 | 0.70 | 74.6 % | 44 % | 41 | 189 |
| 0.35 | 0.50 | 78.6 % | 50 % | 21 | 304 |
| 0.25 | 0.50 | 82.1 % | 55 % | 70 | 492 |

## Choice

- **Overlap limit 0.50.** Higher limits find hardly more people but add extra boxes.
- **Best box instead of the average.** The boxes fit slightly better (0.876 instead of
  0.867 overlap with the real person at the old limit).
- **Certainty 0.45, unchanged.** Lower values find more people but also far more things
  that are not people. Decide this with the real model on videos of falls (issue #12).

COCO holds everyday photos, not falls seen from a camera near the ceiling, so these
numbers compare settings. They do not say how well ZoneGuard finds falls.
