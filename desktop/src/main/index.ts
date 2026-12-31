import { existsSync, mkdirSync, rmSync, writeFileSync } from 'node:fs';
import { homedir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import {
  app,
  type BrowserWindow,
  clipboard,
  dialog,
  ipcMain,
  type IpcMainEvent,
  type IpcMainInvokeEvent,
  Menu,
  nativeImage,
  nativeTheme,
  net,
  Notification,
  powerSaveBlocker,
  shell,
  Tray,
} from 'electron';
import { type Mode, isUrgent, modeOf, notMonitoringReason, overview } from '../shared/status';
import type { Alert, AppState, Command, PhoneChoice } from '../shared/types';
import { Engine } from './engine';
import { History, toCsv } from './history';
import { newTopic, PhoneAlerts, serverFrom } from './phone';
import { cleanName, historyFrom, isTheme, loadPrefs, savePrefs } from './prefs';
import { Store } from './store';
import { createMainWindow, createMiniWindow, FrameFeed } from './windows';

// Not "ZoneGuard-AI": that folder holds the settings, not the browser's files.
app.setName('ZoneGuard');
app.setPath('userData', process.env['ZONEGUARD_USER_DATA'] ?? join(app.getPath('appData'), 'ZoneGuard'));
if (process.platform === 'win32') app.setAppUserModelId('com.innovatorrobot.zoneguard');

if (app.requestSingleInstanceLock()) {
  void app.whenReady().then(run);
} else {
  app.quit(); // the running app comes to the front instead
}

function enginePath(): string {
  const name = process.platform === 'win32' ? 'zoneguard-engine.exe' : 'zoneguard-engine';
  const own = process.env['ZONEGUARD_ENGINE'];
  if (own) return resolve(own);
  return app.isPackaged
    ? join(process.resourcesPath, 'engine', name)
    : resolve(app.getAppPath(), '..', 'build', name);
}

/** The installed app has no models of its own; people add them to this folder. */
function installedModelsPath(): string {
  const data = process.env['XDG_DATA_HOME'] || join(homedir(), '.local', 'share');
  return join(data, 'ZoneGuard-AI', 'models');
}

function run(): void {
  if (app.isPackaged) process.env['ZONEGUARD_MODELS_DIR'] ||= installedModelsPath();

  const resources = join(app.getAppPath(), 'resources');
  const image = (name: string) => nativeImage.createFromPath(join(resources, `${name}.png`));

  const prefsPath = join(app.getPath('userData'), 'window.json');
  const prefs = loadPrefs(prefsPath);
  nativeTheme.themeSource = prefs.theme === 'auto' ? 'system' : prefs.theme;

  const history = new History(join(app.getPath('userData'), 'history'));
  let savedAlerts = history.load();

  let main: BrowserWindow;
  let mini: BrowserWindow | null = null;
  const feeds = new Map<number, FrameFeed>();
  /** By camera. */
  const engines = new Map<number, Engine>();
  const lastFrames = new Map<number, { frame: Parameters<FrameFeed['push']>; time: number }>();
  let quitting = false;

  const windows = () => [main, mini].filter((window) => window && !window.isDestroyed());
  const store = new Store(prefs.theme, Notification.isSupported(), prefs.history, savedAlerts, prefs.phone, prefs.cameras, prefs.showPose, {
    changed(state) {
      for (const window of windows()) window!.webContents.send('state', state);
      onState(state);
      saveAlerts(state.alerts);
    },
    command: (id, command) => engines.get(id)?.send(command),
    alerted: (alert, repeated) => announce(alert, repeated),
    takePicture(alert) {
      const last = lastFrames.get(alert.cameraId ?? 0);
      if (!last || Date.now() - last.time >= 5000) return false;
      return prefs.history.savePictures && history.savePicture(alert.id, last.frame[2]);
    },
  });
  savePrefs(prefsPath, prefs); // the topic was made just now on the first start
  // Electron's own fetch follows the proxy settings of the computer.
  const phone = new PhoneAlerts(prefs.phone, (url, options) => net.fetch(url, options), (status) =>
    store.setPhoneStatus(status),
  );

  // --- Cameras: each has its own detection program, so a crash of one does not stop the others ---

  /** The first camera uses the usual settings file of the detection program. */
  const settingsPathOf = (id: number) =>
    id === 1 ? undefined : join(app.getPath('userData'), 'cameras', `${id}.json`);

  function startEngine(id: number): void {
    const path = settingsPathOf(id);
    if (path) mkdirSync(dirname(path), { recursive: true, mode: 0o700 });
    const engine = new Engine(
      enginePath(),
      {
        message: (message) => store.onEngineMessage(id, message),
        frame(details, jpeg) {
          if (store.camera(id)?.phase !== 'running') return;
          lastFrames.set(id, { frame: [id, details, jpeg], time: Date.now() });
          for (const feed of feeds.values()) feed.push(id, details, jpeg);
        },
        down: (failed) => store.onEngineDown(id, failed),
      },
      path,
    );
    engines.set(id, engine);
    engine.start();
  }

  function saveCameras(): void {
    prefs.cameras = store.state.cameras.map(({ id, name }) => ({ id, name }));
    savePrefs(prefsPath, prefs);
  }

  function addCamera(): void {
    const id = prefs.nextCameraId;
    if (!store.addCamera(id)) return;
    prefs.nextCameraId = id + 1;
    saveCameras();
    startEngine(id);
  }

  async function askToRemove(id: number): Promise<void> {
    const camera = store.camera(id);
    if (!camera) return;
    const { response } = await dialog.showMessageBox(main, {
      type: 'question',
      message: `Remove ${camera.name}?`,
      detail: 'It is no longer monitored, and its zones are lost. Its alerts stay in the list.',
      buttons: ['Remove', 'Cancel'],
      defaultId: 1,
      cancelId: 1,
      noLink: true,
    });
    if (response !== 0 || !store.removeCamera(id)) return;
    saveCameras();
    forgetPictures(id);
    const engine = engines.get(id);
    engines.delete(id);
    await engine?.quit(); // it saves its file once more
    const path = settingsPathOf(id);
    if (path) rmSync(path, { force: true });
  }

  function forgetPictures(id: number): void {
    lastFrames.delete(id);
    for (const feed of feeds.values()) feed.clear(id);
  }

  // --- Alerts ---

  function saveAlerts(alerts: Alert[]): void {
    if (alerts === savedAlerts) return;
    savedAlerts = alerts;
    history.save(alerts);
    store.setHistoryProblem(history.problem);
  }

  function deleteOld(): void {
    store.deleteOldAlerts();
    history.deleteLeftovers(Date.now() - prefs.history.keepDays * 24 * 60 * 60 * 1000);
  }

  function setPhone(choice: Partial<PhoneChoice>): void {
    prefs.phone = { ...prefs.phone, ...choice };
    savePrefs(prefsPath, prefs);
    store.setPhone(prefs.phone);
    phone.setChoice(prefs.phone);
  }

  async function askForNewTopic(): Promise<void> {
    const { response } = await dialog.showMessageBox(main, {
      type: 'question',
      message: 'Use a new topic?',
      detail: 'Phones that use the old one get no more alerts until they subscribe to the new one.',
      buttons: ['New topic', 'Cancel'],
      defaultId: 1,
      cancelId: 1,
      noLink: true,
    });
    if (response === 0) setPhone({ topic: newTopic() });
  }

  async function askToDelete(): Promise<void> {
    const { response } = await dialog.showMessageBox(main, {
      type: 'question',
      message: 'Delete the alert history?',
      detail: 'This also deletes the saved pictures and cannot be undone. Alerts that are not acknowledged stay.',
      buttons: ['Delete', 'Cancel'],
      defaultId: 1,
      cancelId: 1,
      noLink: true,
    });
    if (response === 0) store.deleteAlerts();
  }

  async function exportAlerts(): Promise<void> {
    const { filePath } = await dialog.showSaveDialog(main, {
      title: 'Export alerts',
      defaultPath: join(app.getPath('documents'), 'zoneguard-alerts.csv'),
      filters: [{ name: 'Table (CSV)', extensions: ['csv'] }],
    });
    if (!filePath) return;
    try {
      writeFileSync(filePath, toCsv(store.state.alerts));
    } catch (error) {
      dialog.showErrorBox('The alerts were not exported', String((error as Error).message));
    }
  }

  const shown = new Set<Notification>(); // else they are collected and lose their click
  function announce(alert: Alert, repeated: boolean): void {
    const { settings } = store.state;
    phone.send(alert, repeated);
    if (settings.sound && !main.isDestroyed()) main.webContents.send('alarm');
    if (!settings.desktop || repeated || !Notification.isSupported()) return;
    const urgent = isUrgent(alert.kind);
    const notification = new Notification({
      title: alert.title,
      body: alert.detail,
      icon: image(urgent ? 'tray-alarm@2x' : 'icon'),
      silent: true, // the app has its own alarm sound
      urgency: urgent ? 'critical' : 'normal',
      timeoutType: urgent ? 'never' : 'default',
    });
    shown.add(notification);
    notification.on('click', showMain);
    notification.on('close', () => shown.delete(notification));
    notification.show();
  }

  // --- Tray and power ---

  const LABELS: Record<Mode, string> = {
    alarm: 'Alert, not acknowledged',
    lost: 'Not monitoring',
    partly: 'Not all cameras are monitored',
    slow: 'Monitoring, slow video',
    zonesOff: 'All zones off',
    monitoring: 'Monitoring',
    connecting: 'Connecting…',
    stopped: 'Stopped',
  };
  const ICONS: Record<Mode, string> = {
    alarm: 'tray-alarm',
    lost: 'tray-lost',
    partly: 'tray-lost',
    slow: 'tray-lost',
    zonesOff: 'tray-lost',
    monitoring: 'tray-monitoring',
    connecting: 'tray-stopped',
    stopped: 'tray-stopped',
  };
  let tray: Tray | null = null;
  try {
    tray = new Tray(image('tray-stopped'));
    tray.on('click', showMain);
  } catch {
    // Some desktops have no tray; closing the window then still asks first.
  }
  let trayMode: Mode | '' = '';
  let blocker = -1;
  const sourceKeys = new Map<number, string>();

  function onState(state: AppState): void {
    for (const { id, sourceKey, phase } of state.cameras) {
      if (sourceKeys.get(id) !== sourceKey) {
        sourceKeys.set(id, sourceKey);
        forgetPictures(id);
      } else if (phase !== 'running') {
        for (const feed of feeds.values()) feed.clear(id);
      }
    }
    for (const feed of feeds.values()) feed.large = state.shown;

    // A computer that goes to sleep watches nobody.
    const awake = blocker >= 0;
    if (store.monitoring && !awake) blocker = powerSaveBlocker.start('prevent-app-suspension');
    if (!store.monitoring && awake) {
      powerSaveBlocker.stop(blocker);
      blocker = -1;
    }

    const mode = modeOf(state);
    if (!tray || mode === trayMode) return;
    trayMode = mode;
    tray.setImage(image(ICONS[mode]));
    tray.setToolTip(`ZoneGuard: ${LABELS[mode]}`);
    tray.setContextMenu(
      Menu.buildFromTemplate([
        { label: LABELS[mode], enabled: false },
        { type: 'separator' },
        { label: 'Open ZoneGuard', click: showMain },
        { label: 'Acknowledge', visible: mode === 'alarm', click: () => store.acknowledge() },
        {
          label: store.monitoring ? 'Stop monitoring and quit' : 'Quit',
          click: () => app.quit(),
        },
      ]),
    );
  }

  // --- Windows ---

  function remember(window: BrowserWindow, key: 'main' | 'mini'): void {
    prefs[key] = window.getNormalBounds();
    savePrefs(prefsPath, prefs);
  }

  function addFeed(window: BrowserWindow): void {
    const { id } = window.webContents;
    const feed = new FrameFeed(window);
    feed.large = store.state.shown;
    feeds.set(id, feed);
    window.on('closed', () => feeds.delete(id));
  }

  function showMain(): void {
    if (mini) {
      const window = mini;
      mini = null;
      remember(window, 'mini');
      window.destroy();
    }
    if (main.isMinimized()) main.restore();
    main.show();
    main.focus();
  }

  function showMini(): void {
    if (mini) return;
    const window = createMiniWindow(prefs.mini);
    mini = window;
    addFeed(window);
    window.once('ready-to-show', () => {
      if (window.isDestroyed()) return;
      window.show();
      main.hide();
    });
    window.on('close', (event) => {
      if (quitting) return;
      event.preventDefault();
      showMain();
    });
  }

  let asking = false;
  async function onCloseMain(): Promise<void> {
    if (!store.monitoring) {
      app.quit();
      return;
    }
    if (asking) return;
    asking = true;
    const { response } = await dialog.showMessageBox(main, {
      type: 'question',
      message: 'Keep monitoring in the background?',
      detail:
        'Alerts still sound while the window is closed. Open ZoneGuard again to get the window back.',
      buttons: ['Keep monitoring', 'Stop and quit', 'Cancel'],
      defaultId: 0,
      cancelId: 2,
      noLink: true,
    });
    asking = false;
    if (response === 0) main.hide();
    if (response === 1) app.quit();
  }

  main = createMainWindow(prefs.main);
  addFeed(main);
  main.once('ready-to-show', () => main.show());
  for (const name of ['maximize', 'unmaximize'] as const) {
    main.on(name as 'maximize', () => main.webContents.send('maximized', main.isMaximized()));
  }
  main.on('close', (event) => {
    remember(main, 'main');
    if (quitting) return;
    event.preventDefault();
    void onCloseMain();
  });

  app.on('second-instance', showMain);
  app.on('activate', showMain);
  app.on('window-all-closed', () => {}); // `before-quit` decides when it ends
  app.on('before-quit', (event) => {
    if (quitting) return;
    event.preventDefault();
    quitting = true;
    void Promise.all([...engines.values()].map((engine) => engine.quit())).finally(() => app.quit());
  });

  // --- What the windows may ask for ---

  const commands: { [K in keyof Command]: (...args: Command[K]) => void } = {
    start: (id, source) => {
      if (typeof source === 'string') store.start(id, source.trim());
    },
    startAll: () => store.startAll(),
    stop: (id) => store.stop(typeof id === 'number' ? id : undefined),
    addCamera,
    renameCamera: (id, name) => {
      store.renameCamera(id, cleanName(name));
      saveCameras();
    },
    removeCamera: (id) => void askToRemove(id),
    look: (id) => store.look(id),
    // The engine checks zones and settings and answers with what it uses.
    setZones: (id, zones) => {
      if (Array.isArray(zones)) store.setZones(id, zones);
    },
    setSettings: (settings) => store.setSettings(settings),
    setTheme: (theme) => {
      if (!isTheme(theme)) return;
      prefs.theme = theme;
      savePrefs(prefsPath, prefs);
      nativeTheme.themeSource = theme === 'auto' ? 'system' : theme;
      store.setTheme(theme);
    },
    setShowPose: (show) => {
      prefs.showPose = show === true;
      savePrefs(prefsPath, prefs);
      store.setShowPose(prefs.showPose);
    },
    acknowledge: () => store.acknowledge(),
    markFalseAlarm: (id, falseAlarm) => store.markFalseAlarm(id, falseAlarm === true),
    setHistory: (choice) => {
      prefs.history = historyFrom({ ...prefs.history, ...choice });
      savePrefs(prefsPath, prefs);
      store.setHistory(prefs.history);
    },
    setPhone: ({ on, server }) => {
      const address = server === undefined ? null : serverFrom(server);
      const changed = address !== null && address !== prefs.phone.server;
      if (typeof on === 'boolean' || changed) {
        setPhone({ ...(typeof on === 'boolean' && { on }), ...(changed && { server: address }) });
      }
    },
    newTopic: () => void askForNewTopic(),
    copyTopic: () => clipboard.writeText(prefs.phone.topic),
    deleteAlerts: () => void askToDelete(),
    exportAlerts: () => void exportAlerts(),
    testAlert: () => store.testAlert(),
    openModels: () => {
      const [problem] = store.state.cameras.flatMap((camera) => camera.modelProblems);
      if (!problem) return;
      const folder = dirname(problem.path);
      try {
        mkdirSync(folder, { recursive: true });
      } catch (error) {
        console.error(error); // openPath then has nothing to open
      }
      void shell.openPath(folder);
    },
    openMini: showMini,
    closeMini: showMain,
    minimize: () => main.minimize(),
    toggleMaximize: () => (main.isMaximized() ? main.unmaximize() : main.maximize()),
    close: () => main.close(),
  };
  const isOurs = ({ sender, senderFrame }: IpcMainEvent | IpcMainInvokeEvent) =>
    feeds.has(sender.id) && senderFrame === sender.mainFrame;

  ipcMain.on('command', (event, name: string, args: unknown[]) => {
    if (!isOurs(event) || !Object.hasOwn(commands, name) || !Array.isArray(args)) return;
    (commands[name as keyof Command] as (...values: unknown[]) => void)(...args);
  });
  ipcMain.on('frame-done', (event) => {
    if (isOurs(event)) feeds.get(event.sender.id)?.done();
  });
  ipcMain.on('frames-wanted', (event) => {
    if (!isOurs(event)) return;
    const feed = feeds.get(event.sender.id);
    for (const { frame } of lastFrames.values()) feed?.push(...frame);
    feed?.done();
  });
  ipcMain.handle('state', (event) => (isOurs(event) ? store.state : null));
  ipcMain.handle('saved-picture', (event, id: unknown) =>
    isOurs(event) && Number.isSafeInteger(id) ? history.readPicture(id as number) : null,
  );
  ipcMain.handle('choose-video', async (event) => {
    if (!isOurs(event)) return null;
    const { filePaths } = await dialog.showOpenDialog(main, {
      title: 'Open video file',
      properties: ['openFile'],
      filters: [
        { name: 'Video files', extensions: ['mp4', 'avi', 'mov', 'mkv', 'webm', 'm4v'] },
        { name: 'All files', extensions: ['*'] },
      ],
    });
    return filePaths[0] ?? null;
  });

  onState(store.state);
  store.setHistoryProblem(history.problem);
  deleteOld();
  // Not at once when the number of days changes: a typing mistake would delete too much.
  setInterval(deleteOld, 60 * 60 * 1000);
  for (const { id } of prefs.cameras) startEngine(id);
  if (!existsSync(enginePath())) {
    console.error(`The detection program is missing: ${enginePath()}. Build it first, see README.`);
  }
  // Written for a person who reads the log, not only for the title bar.
  if (process.env['ZONEGUARD_LOG']) {
    setInterval(() => {
      const { camera } = overview(store.state);
      console.error('status:', modeOf(store.state), camera ? notMonitoringReason(camera) : '');
    }, 5000);
  }
}
