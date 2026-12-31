# ZoneGuard desktop app (Electron)

The new interface of ZoneGuard. Detection, zones and settings stay in the C++
program `zoneguard-engine`, which this app runs in the background.

## Install it (Ubuntu 24.04)

```bash
sudo apt install ./zoneguard_0.1.0_ubuntu24.04_amd64.deb
```

Then open **ZoneGuard** from the list of apps. `sudo apt remove zoneguard`
removes it and keeps your settings.

The detection models are not part of the package. Put these files in
`~/.local/share/ZoneGuard-AI/models` (**Open folder** on the start screen opens
it) and start ZoneGuard again: `detector.onnx` and `pose.onnx`.
`python3 tools/get_models.py` downloads them there. If a model came with a
`*.manifest.json`, or the detector with a `detector.onnx.data`, add that too.

### Build the package

On Ubuntu 24.04, follow the steps below up to `npx install-electron`, then:

```bash
npm run dist
```

The package appears in `dist/`. It uses the Qt and OpenCV packages of Ubuntu, so
it does not fit other versions. When CI is switched on
(it is off at the moment), it also builds one for every push, installs it on a clean
computer and tests it, and a tag such as `v0.1.0`, equal to the version in
`package.json`, publishes it under Releases.

## Run it without installing

Needs Node.js 22.12 or newer. From the folder of the repository:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j --target zoneguard-engine
cd desktop
npm ci
npx install-electron
npm start
```

"The SUID sandbox helper binary was found, but is not configured correctly"
(Ubuntu 24.04 and newer) is solved once per installation with:

```bash
sudo chown root:root node_modules/electron/dist/chrome-sandbox
sudo chmod 4755 node_modules/electron/dist/chrome-sandbox
```

The engine only builds on Linux for now.

## Parts

- `src/main/`: starts and watches the engine, windows, tray icon, notifications.
  Only this part knows full camera addresses.
- `src/preload/`: the few functions that the windows may call.
- `src/renderer/`: the interface (React).
- `src/shared/`: types and rules used by all of them.
- `tools/make-icons.mjs`: draws the icons in `resources/`.
- `tools/make-installer.mjs`: builds the package.

[docs/engine-protocol.md](../docs/engine-protocol.md) describes how the app and
the engine talk to each other.

Each camera has its own engine, with its own settings file, so a crash of one does not
stop the others. All follow the settings of the first camera.

If an engine crashes or hangs, the app says that this camera is not monitored, starts it
again and continues with the same camera. After 30 seconds without success it raises an
alert.

## Develop

```bash
npm run dev        # reloads the interface after every change
npm run check      # types
npm test           # unit tests
npm run test:app   # drives the real app with the real engine
```

`npm run test:app` uses small stand-in models. Without a screen, put
`xvfb-run -a` in front of it. `ZONEGUARD_APP=/opt/ZoneGuard/zoneguard node
test/app/run.mjs` tests the installed app. Screenshots are saved in `test/app/output`.

| Variable | Use |
| --- | --- |
| `ZONEGUARD_ENGINE` | Path of the engine (default `../build/zoneguard-engine`) |
| `ZONEGUARD_MODELS_DIR` | Folder with the ONNX models |
| `ZONEGUARD_SETTINGS` | Settings file |
| `ZONEGUARD_USER_DATA` | Folder for window data |
