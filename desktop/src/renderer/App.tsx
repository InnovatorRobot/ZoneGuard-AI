import { useEffect, useRef, useState } from 'react';
import alarmSound from '../../../assets/alarm.wav';
import { modeOf } from '../shared/status';
import type { AppState } from '../shared/types';
import { Alerts } from './Alerts';
import { api } from './api';
import { canFinish, canUndo, type Draft, finish, undo, withPoints } from './draft';
import { usePicture, useAppState, useToast } from './hooks';
import { Bell, Check, Pentagon, TriangleAlert, Undo2, VideoOff, X } from './icons';
import { PictureView } from './PictureView';
import { SavedPicture } from './SavedPicture';
import { Settings } from './Settings';
import { Connecting, StartScreen } from './StartScreen';
import { clock, TitleBar } from './TitleBar';
import { Button, Choices } from './ui';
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

function Mini({ state }: { state: AppState }) {
  const picture = usePicture(state.sourceKey);
  return (
    <div className="window mini">
      <TitleBar state={state} mini />
      <main className="stage">
        {picture && (
          <PictureView
            picture={picture}
            zones={state.zones}
            live={modeOf(state) !== 'lost' && state.phase === 'running' && !state.cameraLost}
            faded={state.phase !== 'running' || state.cameraLost || state.engine !== 'ready'}
            small
          />
        )}
      </main>
    </div>
  );
}

function Main({ state }: { state: AppState }) {
  useAlarm(state);
  const picture = usePicture(state.sourceKey);
  const [tab, setTab] = useState<'alerts' | 'zones'>('alerts');
  const [selected, setSelected] = useState<number | null>(null);
  const [draft, setDraft] = useState<Draft | null>(null);
  const [settingsOpen, setSettingsOpen] = useState(false);
  const [pictureId, setPictureId] = useState<number | null>(null);
  const [toast, setToast] = useToast();
  const [maximized, setMaximized] = useState(false);
  useEffect(() => api.onMaximized(setMaximized), []);

  // A half-drawn zone belongs to the picture of the source it was started on.
  useEffect(() => {
    setDraft(null);
    setSelected(null);
    setToast(null);
  }, [state.sourceKey, setToast]);

  const editing = draft && picture ? draft : null;
  const working = state.engine === 'ready' && !state.cameraLost && !state.stalled;
  const live = state.phase === 'running' && working;

  const done = () => {
    if (!editing || !canFinish(editing, state.zones)) return;
    api.send('setZones', finish(editing, state.zones));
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
  useEffect(() => setPictureId(null), [unseen]);
  const saved = state.alerts.find((alert) => alert.id === pictureId && alert.picture);
  const { problem } = state.phoneStatus;
  const notices = [
    state.settingsProblem,
    state.saveProblem,
    state.zoneProblem,
    state.historyProblem,
    problem && `Phone alert: ${problem}`,
  ].filter(Boolean);

  return (
    <div className={`window ${maximized ? 'maximized' : ''}`}>
      <TitleBar
        state={state}
        editing={!!editing}
        settingsOpen={settingsOpen}
        onSettings={() => setSettingsOpen(!settingsOpen)}
      />
      <div className="body">
        <main className={`stage ${picture && (state.phase === 'running' || editing) ? 'shown' : ''}`}>
          {picture && (state.phase === 'running' || editing) ? (
            <PictureView
              picture={picture}
              zones={state.zones}
              selected={tab === 'zones' && !settingsOpen ? selected : null}
              live={live}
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
        </main>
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
              ) : (
                <Zones
                  state={state}
                  hasPicture={!!picture}
                  selected={selected}
                  onSelect={setSelected}
                  onEdit={setDraft}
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
