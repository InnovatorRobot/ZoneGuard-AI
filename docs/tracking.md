# Following people

`src/core/tracker.*` gives everybody a number and keeps it from frame to frame. A
fall is a change within about two seconds, so a person who gets a new number during it
could lose their past. `fall_rules.*` therefore continues somebody who vanished nearby.

1. `box_motion.*` estimates where each person should be now.
2. `pairing.*` matches those places with the people found, so that the boxes overlap as
   much as possible in total.
3. A known person whose box overlaps too little is recognised by their place and size. This
   happens when somebody falls while the detector does not see them.

## Comparison with the earlier tracker

December 2026, made-up movements of 6 to 15 seconds at 8, 15 and 25 frames per second, 150
runs each, with inexact boxes and gaps of 0.3 to 1 second in which the detector sees nobody.
**Not real videos.** The limits were chosen on some of these movements with other random
numbers; those marked * were only used for the comparison. The numbers say how often one run
gave somebody a new number, on average.

| Movement | Earlier | Now |
|---|---|---|
| Fall | 0.90 | 0.00 |
| Fall, with gaps | 0.98 | 0.06 |
| Fall that is not seen | 1.00 | 0.00 |
| Fall beside a helper * | 1.09 | 0.19 |
| Fall that is not seen, beside a helper * | 1.05 | 0.34 |
| Walking, with gaps | 2.99 | 0.07 |
| Stopping and turning, with gaps | 2.68 | 0.87 |
| Two people side by side, with gaps | 1.62 | 0.28 |
| Two people cross, one is hidden | 0.00 | 0.04 |
| Three people on winding paths, with gaps * | 9.13 | 5.01 |
| Five people walking, with gaps | 6.08 | 0.39 |

**Known limit:** when somebody leaves the picture and another person of about the same
size appears at the same place within 1.2 seconds, both get the same number.
