import { useEffect, useState } from 'react';
import { MAX_CAMERAS } from '../shared/status';
import type { AppState, Settings as Values, ThemeChoice } from '../shared/types';
import { api } from './api';
import { Bell, BellRing, ImageIcon, Monitor, Moon, PersonStanding, Plus, Sun, Trash2, Volume2, X } from './icons';
import { PhoneSettings } from './PhoneSettings';
import { Button, type Choice, Choices, IconButton, NameField, NumberField, Switch } from './ui';

const THEMES: Choice<ThemeChoice>[] = [
  { value: 'auto', label: 'Auto', icon: Monitor },
  { value: 'dark', label: 'Dark', icon: Moon },
  { value: 'light', label: 'Light', icon: Sun },
];

function useSpeaker(): boolean {
  const [found, setFound] = useState(true);
  useEffect(() => {
    const check = () =>
      void navigator.mediaDevices
        .enumerateDevices()
        .then((devices) => setFound(devices.some(({ kind }) => kind === 'audiooutput')))
        .catch(() => {});
    check();
    navigator.mediaDevices.addEventListener('devicechange', check);
    return () => navigator.mediaDevices.removeEventListener('devicechange', check);
  }, []);
  return found;
}

export function Settings({ state, onClose }: { state: AppState; onClose: () => void }) {
  const { settings, history } = state;
  const speaker = useSpeaker();
  const set = (part: Partial<Values>) => api.send('setSettings', part);

  return (
    <div className="settings scroll enter">
      <div className="settings-title">
        <h2>Settings</h2>
        <IconButton label="Close settings" icon={X} onClick={onClose} />
      </div>
      <div className="camera-names">
        {state.cameras.map(({ id, name }, index) => (
          <NameField
            key={id}
            label={state.cameras.length > 1 ? `Name of camera ${index + 1}` : 'Name of the camera'}
            value={name}
            onChange={(value) => api.send('renameCamera', id, value)}
            action={
              state.cameras.length > 1 && (
                <IconButton
                  label={`Remove ${name}`}
                  icon={Trash2}
                  onClick={() => api.send('removeCamera', id)}
                />
              )
            }
          />
        ))}
      </div>
      {state.cameras.length < MAX_CAMERAS ? (
        <Button
          label="Add camera"
          icon={Plus}
          size="large"
          className="wide"
          onClick={() => {
            api.send('addCamera');
            onClose();
          }}
        />
      ) : (
        <p className="hint">ZoneGuard can use up to {MAX_CAMERAS} cameras.</p>
      )}
      <hr />
      <div className="setting">
        <Volume2 size={20} aria-hidden />
        <span>Alarm sound</span>
        <Switch label="Alarm sound" on={settings.sound} onChange={(sound) => set({ sound })} />
      </div>
      {settings.sound && !speaker && (
        <p className="hint warning">No speaker was found on this computer.</p>
      )}
      <div className="setting">
        <Bell size={20} aria-hidden />
        <span>Desktop notification</span>
        <Switch
          label="Desktop notification"
          on={settings.desktop}
          onChange={(desktop) => set({ desktop })}
        />
      </div>
      {settings.desktop && !state.notifications && (
        <p className="hint warning">This computer cannot show notifications.</p>
      )}
      <Button
        label="Send test alert"
        icon={BellRing}
        size="large"
        className="wide"
        onClick={() => api.send('testAlert')}
      />
      <hr />
      <NumberField
        label="Repeat at most every"
        unit="s"
        value={settings.cooldownSeconds}
        min={0}
        max={600}
        step={1}
        onChange={(cooldownSeconds) => set({ cooldownSeconds })}
      />
      <NumberField
        label="Time to confirm a fall"
        unit="s"
        value={settings.confirmMs / 1000}
        min={0}
        max={5}
        step={0.1}
        onChange={(seconds) => set({ confirmMs: Math.round(seconds * 1000) })}
      />
      <NumberField
        label="Alert after lying for"
        unit="s"
        value={settings.lyingAlertMs / 1000}
        min={1}
        max={3600}
        step={1}
        onChange={(seconds) => set({ lyingAlertMs: seconds * 1000 })}
      />
      <hr />
      <PhoneSettings state={state} />
      <hr />
      <span className="label">Alert history</span>
      <div className="setting">
        <ImageIcon size={20} aria-hidden />
        <span>Save a picture of falls</span>
        <Switch
          label="Save a picture of falls"
          on={history.savePictures}
          onChange={(savePictures) => api.send('setHistory', { savePictures })}
        />
      </div>
      <p className="hint">
        {history.savePictures
          ? 'Pictures stay on this computer. Only use this if the people you film agree.'
          : 'No new pictures are saved.'}
      </p>
      <NumberField
        label="Days to keep alerts"
        unit=""
        value={history.keepDays}
        min={1}
        max={365}
        step={1}
        onChange={(keepDays) => api.send('setHistory', { keepDays })}
      />
      <hr />
      <span className="label">Picture</span>
      <div className="setting">
        <PersonStanding size={20} aria-hidden />
        <span>Show the body pose</span>
        <Switch
          label="Show the body pose"
          on={state.showPose}
          onChange={(show) => api.send('setShowPose', show)}
        />
      </div>
      <hr />
      <span className="label">Theme</span>
      <Choices
        label="Theme"
        look="segments"
        value={state.theme}
        choices={THEMES}
        onChange={(theme) => api.send('setTheme', theme)}
      />
      <div className="space" />
      <p className="hint">ZoneGuard can miss falls. Don’t rely on it as the only safeguard.</p>
    </div>
  );
}
