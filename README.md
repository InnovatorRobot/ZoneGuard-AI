# ZoneGuard

ZoneGuard watches your cameras and raises an alarm when somebody falls, enters a place
they should not, stays too long, or has not been seen for hours. You draw zones to choose
what matters where. Everything runs on your own computer, and it is free and open source.

**ZoneGuard can miss falls. Don't rely on it as the only safeguard.**

![Somebody falls in the bedroom and the bar turns red; then somebody enters a no-entry zone at a door](assets/zoneguard-demo.gif)

[Watch the full demo](assets/zoneguard-demo.mp4) (1 minute, with sound).

The demo shows the real app with its real detection models on real video. The fall is
acted. The recordings are from [GMDCSA-24](https://github.com/ekramalam/GMDCSA24-A-Dataset-for-Human-Fall-Detection-in-Videos)
by Ekram Alam ([licence](assets/zoneguard-demo.LICENSE.txt)); the clips were joined and cropped, and the
faces blurred. The alarm sound was added afterwards. One demo says little about accuracy:
[docs/falls.md](docs/falls.md) has the results of 160 videos.

## What it does

- **Falls**: finds people, follows them and confirms a fall over several pictures.
- **No entry**: an alert when somebody steps into an area, always or only at certain times.
- **Time limit**: an alert when somebody stays in an area for too long.
- **Nobody seen**: an alert when nobody was in a room for hours, for example for a
  relative who lives alone.
- **Several cameras** (new app): up to six side by side, each with its own zones. Alerts
  name the camera. See [Several cameras](#several-cameras) for how many your computer can manage.
- **Zones**: monitor an area, allow lying down on a bed or sofa, or ignore a spot.
- **Alerts**: a red bar, an alarm sound and a desktop notification, until you
  acknowledge them.
- **Long lying**: an alert when somebody stays on the floor, even if no fall was seen.
- **Says when it can't watch**: a lost camera or a stopped detection is shown at once
  and restarted automatically.
- **Dark and light theme**, a tray icon and a mini window that stays on top.

## Install (Ubuntu 24.04)

**This is a test version.** It has only been tested with videos, not yet with real cameras.

1. Download `zoneguard_0.1.0_ubuntu24.04_amd64.deb` from
   [Releases](https://github.com/InnovatorRobot/ZoneGuard-AI/releases) and install it, in the
   folder where it was saved:

   ```bash
   sudo apt install ./zoneguard_0.1.0_ubuntu24.04_amd64.deb
   ```

2. Download the two models that find people and their joints (42 MB). They are not in the
   package:

   ```bash
   git clone --depth 1 https://github.com/InnovatorRobot/ZoneGuard-AI.git
   python3 ZoneGuard-AI/tools/get_models.py
   ```

3. Open **ZoneGuard** from the list of apps.

To remove it: `sudo apt purge zoneguard`. You can also
[build the package yourself](desktop/README.md#build-the-package).

More in [docs/models.md](docs/models.md).

**ZoneGuard misses some falls and raises false alarms.** Don't rely on it alone for
somebody's safety. [docs/falls.md](docs/falls.md) says how well it works and where it fails.

## Two apps

| | New app | Qt app |
|---|---|---|
| Where | [`desktop/`](desktop/README.md) (Electron) | `src/ui/` (Qt Widgets) |
| Get it | installer for Ubuntu 24.04 | build it yourself, see below |

Both use the same C++ detection, zones and settings. The Qt app stays until the new
one is ready. Don't run both at once: they share one settings file.

## How it works

ZoneGuard follows the steps of the original `Human-Falling-Detect-Tracks` project (find
people, find their joints, see what they do) in C++ with ONNX Runtime. It also
searches a turned copy of each picture, to find people who are lying down.

```
Camera / Video / RTSP
        │
        ▼
  Person detector  (YOLOX, also on a turned copy)
        │
        ▼
  Pose estimator   (RTMPose)  → 13 keypoints + neck
        │
        ▼
  Tracker          (expected position, 1.2 s of poses per person)
        │
        ▼
  Fall rules       (how far the body drops, and whether it lies flat)
        │
        ▼
  Fall confirmation (0.2 s of agreeing predictions)
        │
        ▼
  Zone check + Alerts
```

## Zones

With no zones, the full frame is monitored. Once you draw a zone, only enabled
zones raise alerts. A fall inside overlapping zones is reported for each of them.

Draw a zone with **Add zone**, or select one and press **Edit shape**. Drag a point
to move it, click a line to add a point and right-click a point to remove it.
Ctrl+Z takes back the last change. Zones whose lines cross or that are too small
are refused. After **Stop** the last picture stays, so you can also draw on that.

Select a zone in the list to rename it and to choose its type:

- **Monitor**: falls and long lying raise alerts.
- **No entry** (pool, workshop): somebody standing there for half a second raises an
  alert, once per visit. What counts is where the feet are, so draw the zone on the floor.
  In the new app you can limit this to certain times, for example 22:00 to 06:00 on the
  clock of this computer. Falls raise alerts at any time.
- **Time limit** (front door, stairs): staying longer than the chosen minutes raises an
  alert, once per stay; the feet count here too. If the camera loses sight of somebody, the
  time goes on when a person appears in the zone again within a minute. So somebody who
  takes over the place unseen can get the time of the person before. The time starts again
  after two seconds outside the zone, and when ZoneGuard is started again.
- **Nobody seen** (a whole room): an alert when nobody was in the zone for the chosen hours,
  once per absence. In the new app you can limit it to certain times, for example 08:00 to
  22:00; the time then starts from zero every day. It pauses while the camera is lost or a
  model fails, and starts again when ZoneGuard is started again. In the dark nobody is
  seen either, and a coat on a chair can be mistaken for a person.
- **Rest area** (bed, sofa): lying down is normal; falls still raise alerts.
- **Ignore**: nothing raises alerts, even where it overlaps another zone.

If there is no **Monitor** zone, the rest of the frame stays monitored.

## Several cameras

In the new app, **Settings → Add camera** adds another camera or video. Then you see all
of them side by side; click one to see it large and to draw its zones. **Settings** is also
where you name and remove them.

- An alert names its camera and brings it to the front, unless the camera in front has
  an alert as well.
- If one camera or its detection fails, the others go on. The title bar then says, for
  example, "Monitoring 1 of 2 cameras".
- The other settings, such as the alarm sound, are the same for all cameras.
- After a restart, **Start all** starts them again. A camera that needs a password has to
  be opened by itself, because passwords are never saved.

Every room with people in it needs computing time; empty, quiet rooms need little. The 4-core
server used for testing manages four quiet cameras, or one room with three people and one
quiet camera, see [docs/speed.md](docs/speed.md#several-cameras). The app warns when a
camera is too slow.

## Alerts and lost cameras

A red bar above the video shows the latest alert until you press **Acknowledge**,
which also stops the alarm sound.

The **Alerts** tab keeps the list, in the new app also after a restart. There you can mark a false
alarm, export everything as a table for a spreadsheet, or delete it. Alerts are
deleted after 30 days; **Settings** changes that. Alerts that nobody has acknowledged
stay until somebody does.

**Save a picture of falls** in **Settings** also keeps one picture of each fall or
long lying, to check later what happened. It is off until you switch it on.

Alerts play an alarm sound and show a desktop notification. Use **Send test
alert** to check that you can hear and see them on your computer.

### Alerts on your phone

In the new app, **Settings → Send alerts to a phone** uses [ntfy](https://ntfy.sh),
a free app that needs no account. It is off until you switch it on.

1. Install **ntfy** on the phone.
2. Subscribe there to the topic that ZoneGuard shows. It works like a password: anyone
   who knows it can read your alerts.
3. Press **Send test alert** and check that it arrives, also with the phone locked and
   on silent. Allow ntfy to ring in the phone's settings if it does not.

Only the type, zone name, time and, with several cameras, the name of the camera are sent,
never a picture. If sending fails,
ZoneGuard tries again for an hour and says so. An alert that nobody acknowledges
is sent again every 10 minutes for as long as it goes on. The free server allows 250
messages a day; you can also enter the address of your own ntfy server.

A camera or stream that stops or freezes is reopened automatically. While it is
down, a banner says that nobody is being monitored, and after 30 seconds an alert
is raised.

## Set up the camera

These are starting points, not measured limits. **Test your own room**: act out a fall
onto something soft, at each place that matters, by day and by night.

- **Height and angle**: about 2 to 2.5 m high, looking down at the room. Not straight
  down: the pose model expects to see whole bodies.
- **View**: keep the floor visible. Falls behind a sofa or table can't be seen.
- **Distance**: a person should fill at least a tenth of the picture's height, also when
  lying down.
- **Light**: even light, no strong sun or lamp behind the person. In the dark you need
  a camera with night vision, which has not been tested.
- **Frame rate**: 25 pictures per second is best, 8 is the minimum.
- **People close together** are found less often, so a fall in a group can be missed.

## Limits

ZoneGuard is **not a medical device or an emergency service**. It has no approval of
any kind, and nobody is called when somebody falls. Keep another way to get help, such
as an alarm button.

- It can miss falls. Likely reasons are slow falls, sliding off a chair, hidden or half
  visible people, a head outside the picture, poor light and unusual camera angles.
- It can take things for people, for example clothes on a hook.
- It can raise false alarms, for example when somebody exercises or plays on the floor.
- In 160 test videos it found 61 of 66 acted falls to the floor, with 3 false fall alarms in 81
  everyday videos. Its limits were chosen with the same videos, so expect less, see
  [docs/falls.md](docs/falls.md). **Real falls and false alarms per day have not been measured**
  ([#12](https://github.com/InnovatorRobot/ZoneGuard-AI/issues/12)).
- It only works while the computer, the camera, the network and the app are running.
- Alerts only reach the computer it runs on, unless you set up
  [alerts on your phone](#alerts-on-your-phone). Those need the internet on both sides and
  can arrive late or not at all.

## Privacy

- Video is analysed on your computer and is never sent anywhere or saved. The app
  needs no account.
- Alerts on your phone, if you switch them on, send the type, zone name, time and
  camera name over the internet. The ntfy server can read them and usually keeps them for 12 hours.
- One picture per alert is saved only if you switch that on.
- Zones, settings and the camera address, without its password, are saved in one
  file for each camera, see [Saved zones and settings](#saved-zones-and-settings).
- The new app saves alerts with their time, zone, person number, score and camera, and
  deletes them after 30 days. They and the pictures are in `~/.config/ZoneGuard/history` on Linux.
  Other users of the computer can't open them, but they are not encrypted. Tables you
  export are not deleted automatically.
- People are followed by position only. There is no face recognition.

Before you film other people, tell them and ask for their consent. Don't use
bathrooms, or places where people expect to be alone, without a very good reason.
Many countries have rules about cameras at home, at work and in care, so check yours.

## Fall confirmation

A fall means: the body lies flat, and shortly before the shoulders were at least 1.1
torso lengths higher. Sitting down or going to bed drops less. The body must be seen like
this for about 0.2 seconds, which can be changed under **Settings**. The rules and their
results are in [docs/falls.md](docs/falls.md).

Someone who lies outside a rest area for 10 seconds raises a separate "person on
the ground" alert, even if no fall was seen. That time can be changed too.

## Frame rate

A banner warns when fewer than 8 frames per second are analysed, because a fall can then
be missed.
Several people in view make it slower, see [docs/speed.md](docs/speed.md).

## Saved zones and settings

Zones are saved per camera or video, together with the settings, in
`settings.json` in the app's configuration folder (`~/.config/ZoneGuard-AI` on
Linux). If that file is damaged, the app says so, keeps it as
`settings.json.damaged` and monitors the full frame.

The new app uses this file for its first camera. Each further camera has its own file in
`~/.config/ZoneGuard/cameras`, which is deleted when you remove the camera.

## Build and run the Qt app

Prerequisites:

- CMake >= 3.16
- C++17 compiler
- **Qt6 or Qt5** (Widgets)
- **OpenCV 4**
- **Qt Multimedia** (optional, plays the alarm sound; without it only the system
  beep is used). On Ubuntu: `qt6-multimedia-dev` or `qtmultimedia5-dev`

Notes:

- ONNX Runtime is downloaded and verified by CMake unless `ONNXRUNTIME_ROOT` is set.
  The download is for Linux on x86-64 only.
- Run commands from the repo root (`ZoneGuard-AI/`).

### 1) Configure

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
```

### 2) Build

```bash
cmake --build build -j
```

### 3) Run

```bash
./build/zoneguard
```

Enter a **source** in the toolbar:

- camera index: `0`
- local video file path
- stream URL: `rtsp://...` or `http://...`

Then press **Start**. Opening a camera can take a few seconds; **Cancel** stops
waiting at any time.

Once started, the window shows a camera address without its login details, and
passwords are never saved. After restarting the app, type the full address again
for a camera that needs a password.

### Optional: override models directory at runtime

```bash
ZONEGUARD_MODELS_DIR=/absolute/path/to/models/onnx ./build/zoneguard
```

### Optional: speed and graphics card

`ZONEGUARD_SPEED=1` prints how long each step takes, and `ZONEGUARD_DEVICE=cuda` uses
an NVIDIA graphics card. See [docs/speed.md](docs/speed.md).

### Clean rebuild

```bash
rm -rf build
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

## Tests

```bash
cmake -S . -B build -DZONEGUARD_BUILD_TESTS=ON
cmake --build build -j
ctest --test-dir build --output-on-failure
```

The tests use tiny stand-in models from `tests/data`, so they need no real
weights. They check the logic, not detection accuracy. GoogleTest is downloaded
if it is not installed.

`.github/workflows/ci.yml` runs these tests with Qt 5 and Qt 6, plus memory and thread
checks, clang-tidy, Python lint and the tests of the Electron app. It is **switched off at
the moment**, so run the tests yourself before you change `main`. To switch it on again:
GitHub → **Actions** → **CI** → **Enable workflow**.

## Troubleshooting

- **"Fall detection is unavailable"**: the app needs `detector.onnx` and `pose.onnx`.
  Get them with `python3 tools/get_models.py models/onnx` (for the Qt app; without the
  folder for the installed app). Start stays disabled until both load. The message says for each model whether its file is missing or why it does
  not fit. Keep the `*.manifest.json` of a model beside it: it holds the sizes, limits and
  class names.

- If `cmake --build` fails, include the build directory explicitly:

```bash
cmake --build build -j
```

- Print recent build errors:

```bash
cmake --build build -j 2>&1 | tail -100
```

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md), and [SECURITY.md](SECURITY.md) for security
problems.

## Licence and allowed use

ZoneGuard's own code is under [Apache-2.0](LICENSE). The models are downloaded separately,
and the training data of the pose model has unclear terms. Settle that before you sell
ZoneGuard or use it in a business.
[THIRD_PARTY.md](THIRD_PARTY.md) lists every part with its licence and what is still open.

## Project layout

```
ZoneGuard-AI/
├── CMakeLists.txt          # Qt6/Qt5 + OpenCV + ONNX Runtime build
├── src/
│   ├── main.cpp
│   ├── core/
│   │   ├── detector.*      # finds people (YOLOX)
│   │   ├── pose_estimator.* # finds their joints (RTMPose)
│   │   ├── tracker.*       # gives everybody a number and keeps their poses
│   │   ├── box_motion.*    # where a person will be next (Kalman filter)
│   │   ├── pairing.*       # who is who in the next frame
│   │   ├── duplicates.*    # one measurement per person
│   │   ├── session.*       # opens a model on the CPU or graphics card
│   │   ├── fall_rules.*    # recognises falls and lying from the joints
│   │   ├── drawing.*       # draws people on the picture of the Qt app
│   │   ├── fall_filter.*  # confirms a fall over several predictions
│   │   ├── zone.*          # monitoring zones (ROI) + containment checks
│   │   ├── notification.*  # debounced alert dispatch (pluggable sinks)
│   │   ├── pipeline.*      # threaded processing pipeline
│   │   └── types.h         # shared detection types
│   ├── engine/             # the app without a window, used by desktop/
│   ├── vision/
│   │   ├── frame_source.*  # threaded camera/file/RTSP capture
│   │   └── source_address.* # hides passwords in camera addresses
│   └── ui/
│       ├── alert_notifier.* # alarm sound + desktop notification
│       ├── theme.*         # colours of the dark and light themes
│       ├── control_style.* # flat check, combo and spin boxes
│       ├── settings_store.* # saved zones and settings (JSON)
│       ├── video_widget.*  # QPainter frame + overlay rendering
│       └── main_window.*   # controls + status bar
├── desktop/                # the new app (Electron), see desktop/README.md
├── docs/engine-protocol.md # how the interface and the engine talk
├── models/onnx/            # descriptions (manifests) of the models
├── tools/get_models.py     # downloads the models
```
