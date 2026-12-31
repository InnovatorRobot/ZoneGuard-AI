# Engine protocol (version 8)

`zoneguard-engine` is ZoneGuard without a window. It owns the camera, the
detection, the zones and `settings.json`. The Electron app in `desktop/` starts
it and talks to it over standard input and output, so no network port is open.

- It ends when its input is closed, so it never outlives the app.
- Logs go to standard error.
- Addresses in its messages never contain a camera password (`rtsp://***@cam/1`).

Environment: `ZONEGUARD_MODELS_DIR` (folder with the ONNX models) and
`ZONEGUARD_SETTINGS` (settings file; by default `ZoneGuard-AI/settings.json` in `$XDG_CONFIG_HOME` or `~/.config`).

One engine watches one camera. For several cameras the app starts several engines, each
with its own settings file.

## Commands

One JSON object per line.

| `type` | Fields | Effect |
| --- | --- | --- |
| `start` | `source` | Opens a camera number, file or stream address. Answered by `state`. |
| `stop` | | Stops monitoring. |
| `setZones` | `zones` | Replaces all zones of the current source, or none if one is unusable. Answered by `zones`. |
| `setSettings` | `settings` | Changes the given settings; the others stay. Values out of range are limited. Answered by `settings`. |

`start` also accepts the hidden address of the source that was used last, as long
as the engine was not restarted since.

## Messages

Each message is one byte for its kind, the length of the rest and then the
content. Lengths are unsigned 32-bit little-endian numbers.

- `J`: a JSON object with a `type`, see below.
- `F`: a picture: the length of a JSON object, that object, then a JPEG. The
  object has the `width` and `height` of the original picture, `people` (`id`,
  `x`, `y`, `w`, `h`, `alarm`, `joints`) and `alarmZones` (zone ids).

`joints` are 14 lists of `x`, `y` and certainty (0 to 1): nose, then left and right shoulder,
elbow, wrist, hip, knee and ankle, and last the neck. Left is the person's own left.

All positions are parts of the picture, from 0 to 1. A slow reader only misses
pictures; `J` messages always arrive, in order.

| `type` | Fields |
| --- | --- |
| `ready` | `protocol`, `modelProblems` (list of `path` and `reason`, which is empty when the file is missing). Always the first message. |
| `settings` | `settings`: `cooldownSeconds`, `sound`, `desktop`, `confirmMs`, `lyingAlertMs` |
| `state` | `phase` (`stopped`, `connecting`, `running`), `source`, `sourceKey`, `zones`, `error`, `ended` (a video file is finished) |
| `zones` | `zones` as they are used now, `problem` (why the last change was refused) |
| `problems` | `model`, `cameraLost`, `stalled` (no picture processed for 10 seconds), `slowFps` (0 if fast enough), `settings`, `save`. Empty, false or 0 means no problem. |
| `alert` | `kind`: `fall`, `ground` (lying too long), `entry` (somebody is in a no-entry zone), `stay` (somebody is in a zone for too long), `absence` (nobody was seen in a zone for too long) or `offline` (camera lost for 30 seconds). The first five add `zoneId` and `zone`, the first four also `person`. |
| `alive` | Sent every second. Without it the engine hangs and should be restarted. |
| `error` | `message`: a command was not understood. |

A zone has `id`, `name`, `type` (`monitor`, `noEntry`, `timeLimit`, `absence`, `rest`, `ignore`), `enabled`,
`points` (`[[x, y], …]`), `alertFrom` and `alertTo`: when a `noEntry` or `absence`
zone does its own work, in minutes after midnight. Without them, or with two equal values, always. `maxStaySeconds` is the longest stay in a zone with a
time limit (600 if missing), `maxAbsenceSeconds` the longest time without anybody in an
absence zone (14400 if missing).
