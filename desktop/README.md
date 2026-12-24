# ZoneGuard desktop app (Electron)

The new interface of ZoneGuard. Detection, zones and settings stay in the C++
program `zoneguard-engine`, which this app runs in the background.

## Run it (Linux)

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

There is no installer yet, and the engine only builds on Linux for now.

## Parts

- `src/main/`: starts and watches the engine, windows, tray icon, notifications.
  Only this part knows full camera addresses.
- `src/preload/`: the few functions that the windows may call.
- `src/renderer/`: the interface (React).
- `src/shared/`: types and rules used by all of them.
- `tools/make-icons.mjs`: draws the icons in `resources/`.

[docs/engine-protocol.md](../docs/engine-protocol.md) describes how the app and
the engine talk to each other.

If the engine crashes or hangs, the app says "Not monitoring", starts it again
and continues with the same camera. After 30 seconds without success it raises an
alert.

## Develop

```bash
npm run dev        # reloads the interface after every change
npm run check      # types
npm test           # unit tests
npm run test:app   # drives the real app with the real engine
```

`npm run test:app` uses small stand-in models. Without a screen, put
`xvfb-run -a` in front of it. Screenshots are saved in `test/app/output`.

| Variable | Use |
| --- | --- |
| `ZONEGUARD_ENGINE` | Path of the engine (default `../build/zoneguard-engine`) |
| `ZONEGUARD_MODELS_DIR` | Folder with the ONNX models |
| `ZONEGUARD_SETTINGS` | Settings file |
| `ZONEGUARD_USER_DATA` | Folder for window data |
