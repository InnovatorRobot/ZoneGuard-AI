import { useEffect, useRef, useState } from 'react';
import alarmSound from '../../../assets/alarm.wav';
import { viewOf } from '../shared/status';
import type { AppState, CameraState } from '../shared/types';
import { Alerts } from './Alerts';
import { api } from './api';
import { CameraGrid, CameraStrip } from './Cameras';
import { canFinish, canUndo, type Draft, finish, undo, withPoints } from './draft';
import { useAppState, usePictures, useToast } from './hooks';
import { Bell, Check, LayoutGrid, Pentagon, Square, TriangleAlert, Undo2, VideoOff, X } from './icons';
import { PictureView } from './PictureView';
import { SavedPicture } from './SavedPicture';
import { Settings } from './Settings';
import { Connecting, StartScreen } from './StartScreen';
import { clock, TitleBar } from './TitleBar';
import { Button, Choices, Empty } from './ui';
import { ZoneForm, Zones } from './Zones';

const ALARM_REPEATS = 3;

/** Only the main window plays the alarm; it exists as long as the app runs. */
function useAlarm(state: AppState | null) {
  const audio = useRef<HTMLAudioElement | null>(null);
  const played = useRef(0);
  useEffect(() => {
    const sound = new Audio(alarmSound);
    audio.current = sound;
    sound.addEventListener('ended', () => {
      played.current += 1;
      if (played.current < ALARM_REPEATS) void sound.play().catch(() => {});
    });
    const stop = api.onAlarm(() => {
      played.current = 0;
      sound.currentTime = 0;
      void sound.play().catch(() => {});
    });
    return () => {
      stop();
      sound.pause();
    };
  }, []);

  const silent = !!state && !state.settings.sound;
  const open = !!state?.alerts.some((alert) => alert.status === 'open');
  const wasOpen = useRef(false);
  useEffect(() => {
    // Acknowledged, or switched off.
    if (silent || (wasOpen.current && !open)) audio.current?.pause();
    wasOpen.current = open;
  }, [silent, open]);
}

export function App() {
  const state = useAppState();
  if (!state) return null;
  return api.view === 'mini' ? <Mini state={state} /> : <Main state={state} />;
}

/** Whether the picture shows what happens now. */
const isLive = ({ engine, phase, cameraLost, stalled }: CameraState) =>
  engine === 'ready' && phase === 'running' && !cameraLost && !stalled;

function Mini({ state }: { state: AppState }) {
  const pictures = usePictures(state.cameras);
  const { cameras } = state;
  // The one in front, or else one that works.
  const camera =
    cameras.find(({ id, phase }) => id === state.shown && phase === 'running') ??
    cameras.find(({ phase }) => phase === 'running') ??
    cameras[0]!;
  const picture = pictures(camera);
  return (
    <div className="window mini">
      <TitleBar state={state} mini />
      <main className="stage">
        {picture && (
          <PictureView
            picture={picture}
            zones={camera.zones}
            live={isLive(camera)}
            faded={!isLive(camera)}
            showPose={state.showPose}
            small
          />
        )}
        {picture && cameras.length > 1 && <span className="camera-tag top">{camera.name}</span>}
      </main>
    </div>
  );
}

function Main({ state: app }: { state: AppState }) {
  useAlarm(app);
  const pictures = usePictures(app.cameras);
  const { cameras } = app;
  const several = cameras.length > 1;
  const [tab, setTab] = useState<'alerts' | 'zones'>('alerts');
  const [selected, setSelected] = useState<number | null>(null);
  const [draft, setDraft] = useState<Draft | null>(null);
  const [draftCamera, setDraftCamera] = useState(0);
  const [settingsOpen, setSettingsOpen] = useState(false);
  const [pictureId, setPictureId] = useState<number | null>(null);
  const [toast, setToast] = useToast();
  const [maximized, setMaximized] = useState(false);
  useEffect(() => api.onMaximized(setMaximized), []);

  // An alert of another camera must not throw away a zone that is being drawn.
  const drawnOn = draft && cameras.find(({ id }) => id === draftCamera);
  const camera = drawnOn ?? cameras.find(({ id }) => id === app.shown) ?? null;
  // Without one in front, the panel still needs a camera; the grid covers the rest.
  const state = viewOf(app, camera ?? cameras[0]!);
  const picture = camera && pictures(camera);

  // A half-drawn zone belongs to the picture of the source it was started on.
  useEffect(() => {
    setDraft(null);
    setSelected(null);
    setToast(null);
  }, [state.id, state.sourceKey, setToast]);

  const editing = draft && picture ? draft : null;
  const live = isLive(state);
  const edit = (next: Draft) => {
    setDraftCamera(state.id);
    setDraft(next);
  };

  const done = () => {
    if (!editing || !canFinish(editing, state.zones)) return;
    api.send('setZones', state.id, finish(editing, state.zones));
    setDraft(null);
    setSelected(editing.id || null);
    setToast({ text: 'Zone saved' });
  };

  useEffect(() => {
    if (!editing) return;
    const onKey = (event: KeyboardEvent) => {
      const typing = event.target instanceof HTMLInputElement;
      const control = event.ctrlKey || event.metaKey;
      if (event.key === 'Escape') setDraft(null);
      else if (event.key === 'Enter' && !(event.target instanceof HTMLButtonElement)) done();
      else if (control && event.key.toLowerCase() === 'z' && !typing) {
        event.preventDefault();
        setDraft(undo(editing));
      }
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  });

  const unseen = state.alerts.filter((alert) => alert.status === 'open').length;
  // Something new happened, so show the camera again.
  useEffect(() => setPictureId(null), [unseen, app.shown]);
  const saved = state.alerts.find((alert) => alert.id === pictureId && alert.picture);
  const { problem } = state.phoneStatus;
  const notices = [
    ...new Set(
      cameras.flatMap(({ name, settingsProblem, saveProblem, zoneProblem }) =>
        [settingsProblem, saveProblem, zoneProblem]
          .filter(Boolean)
          .map((text) => (several ? `${name}: ${text}` : text)),
      ),
    ),
    state.historyProblem,
    problem && `Phone alert: ${problem}`,
  ].filter(Boolean);

  return (
    <div className={`window ${maximized ? 'maximized' : ''}`}>
      <TitleBar
        state={app}
        editing={!!editing}
        settingsOpen={settingsOpen}
        onSettings={() => setSettingsOpen(!settingsOpen)}
      />
      <div className="body">
        <div className="cameras-side">
          {!camera && !saved ? (
            <CameraGrid state={app} pictures={pictures} />
          ) : (
            <main className={`stage ${picture && (state.phase === 'running' || editing) ? 'shown' : ''}`}>
              {picture && (state.phase === 'running' || editing) ? (
                <PictureView
                  picture={picture}
                  zones={state.zones}
                  selected={tab === 'zones' && !settingsOpen ? selected : null}
                  live={live}
                  showPose={state.showPose}
                  faded={!live && !editing}
                  draft={editing}
                  onDraft={(points, finished) => editing && setDraft(withPoints(editing, points, finished))}
                />
              ) : state.phase === 'stopped' ? (
                <StartScreen state={state} />
              ) : (
                <Connecting state={state} />
              )}
              {picture && state.phase === 'running' && !live && !editing && (
                <div className="floating still">
                  <VideoOff size={19} aria-hidden />
                  Last picture, {clock(picture.time)}
                </div>
              )}
              {editing && (
                <div className="floating tools enter">
                  <Button
                    label="Undo"
                    icon={Undo2}
                    kind="quiet"
                    disabled={!canUndo(editing)}
                    onClick={() => setDraft(undo(editing))}
                  />
                  <Button label="Cancel" icon={X} kind="quiet" onClick={() => setDraft(null)} />
                  <Button
                    label="Finish"
                    icon={Check}
                    kind="primary"
                    disabled={!canFinish(editing, state.zones)}
                    onClick={done}
                  />
                </div>
              )}
              {saved && !editing && <SavedPicture alert={saved} onClose={() => setPictureId(null)} />}
              {toast && !editing && (
                <div className="floating toast enter" role="status">
                  <span>{toast.text}</span>
                  {toast.undo && (
                    <Button
                      label="Undo"
                      icon={Undo2}
                      kind="quiet"
                      onClick={() => {
                        toast.undo?.();
                        setToast(null);
                      }}
                    />
                  )}
                </div>
              )}
              {several && camera && !editing && !saved && (
                <div className="stage-buttons">
                  {state.phase !== 'stopped' && (
                    <button type="button" onClick={() => api.send('stop', camera.id)}>
                      <Square size={14} aria-hidden />
                      Stop {camera.name}
                    </button>
                  )}
                  <button type="button" onClick={() => api.send('look', null)}>
                    <LayoutGrid size={16} aria-hidden />
                    All cameras
                  </button>
                </div>
              )}
            </main>
          )}
          {several && camera && !editing && <CameraStrip state={app} pictures={pictures} />}
        </div>
        <aside className="panel">
          {notices.map((text) => (
            <div key={text} className="notice" role="alert">
              <TriangleAlert size={18} aria-hidden />
              <p>{text}</p>
            </div>
          ))}
          {settingsOpen ? (
            <Settings state={state} onClose={() => setSettingsOpen(false)} />
          ) : editing ? (
            <ZoneForm draft={editing} zones={state.zones} onChange={setDraft} />
          ) : (
            <>
              <Choices
                label="Panel"
                look="segments"
                value={tab}
                choices={[
                  { value: 'alerts', label: 'Alerts', icon: Bell, badge: unseen },
                  { value: 'zones', label: 'Zones', icon: Pentagon },
                ]}
                onChange={setTab}
              />
              {tab === 'alerts' ? (
                <Alerts state={state} shown={pictureId} onShow={setPictureId} />
              ) : !camera ? (
                <Empty
                  icon={Pentagon}
                  title="Choose a camera"
                  text="Each camera has its own zones. Click a camera to see them."
                />
              ) : (
                <Zones
                  state={state}
                  hasPicture={!!picture}
                  selected={selected}
                  onSelect={setSelected}
                  onEdit={edit}
                  onToast={setToast}
                />
              )}
            </>
          )}
        </aside>
      </div>
    </div>
  );
}
