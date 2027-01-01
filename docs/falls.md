# How falls are recognised

ZoneGuard uses rules instead of a trained model. Everybody can read them in
`src/core/fall_rules.h` and see why there was an alert.

Lengths are measured in torsos (shoulders to hips), so the distance to the camera does
not matter.

- **Flat:** the ankles are less than one torso below the shoulders, and the back leans
  by more than 30 degrees. With less than 0.3 torsos the back does not matter.
- **Fall:** flat, and within the last 2.5 seconds the shoulders were at least 1.1 torsos
  higher. This must be seen for 0.2 seconds (**Time to confirm a fall** in Settings).
- **Lying:** flat with a lean of more than 50 degrees. Outside a rest area it raises
  "Person on the ground" after 10 seconds.

Somebody who gets a new number while falling is still the same person if they appear
within 1.5 seconds and three torsos of the place where they vanished.

## Results

Measured on [GMDCSA-24](https://github.com/ekramalam/GMDCSA24-A-Dataset-for-Human-Fall-Detection-in-Videos)
(MIT licence): 160 short videos of four people in real homes, at 10 pictures per second.

| | Found | False fall alarms |
|---|---|---|
| **First version**, limits chosen with two people, tested on the other two | 29 of 42 falls | 4 of 43 everyday videos |
| **Improved rules**, limits chosen with three people, tested on the fourth, for each in turn | 59 of 66 falls to the floor | 7 of 81 |
| **Limits chosen with all four**, so it looks better than it is | 61 of 66 falls to the floor | 3 of 81 |
| **What ZoneGuard uses now**: the same limits, with the [better detection](models.md#why-yolox-s-and-one-side-at-a-time) | 63 of 66 falls to the floor | 2 of 81 |

- The first row also counts falls onto a bed. ZoneGuard finds 6 of those 13. The body
  hardly drops, so they look like going to bed.
- The alert comes about 0.9 seconds after the fall begins; for nine of ten within 1.5.
- **The frame rate matters.** At 5 pictures per second, the same limits found 52 of 66
  falls instead of 59, with 4 false alarms instead of 2 (measured with an earlier test
  program). An earlier version of this page wrongly said that 5 are as good as 10.
- One everyday video also raised "Person on the ground".

## Where it fails

- **Missed:** falls from sitting on the floor, slow slides to the floor, and falls when
  the legs are out of the picture.
- **False alarms:** push-ups, and dropping onto the bed. Draw a **Rest area** over beds and
  sofas; falls still raise alerts there, but lying does not.

## Not known

- **Real falls.** These were acted, by four healthy adults.
- **False alarms per day.** All everyday videos together last less than 15 minutes.
- Cameras near the ceiling, the dark, blankets, wheelchairs, children and pets.
