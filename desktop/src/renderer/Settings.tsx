import { useEffect, useState } from 'react';
import type { AppState, Settings as Values, ThemeChoice } from '../shared/types';
import { api } from './api';
import { Bell, BellRing, ChevronDown, ImageIcon, Monitor, Moon, Sun, Volume2, X } from './icons';
import { PhoneSettings } from './PhoneSettings';
import { Button, type Choice, Choices, IconButton, NumberField, Switch } from './ui';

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
  const [advanced, setAdvanced] = useState(false);
  const speaker = useSpeaker();
  const set = (part: Partial<Values>) => api.send('setSettings', part);

  return (
    <div className="settings scroll enter">
      <div className="settings-title">
        <h2>Settings</h2>
        <IconButton label="Close settings" icon={X} onClick={onClose} />
      </div>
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
      {/* Only a trained model says how sure it is. */}
      {state.fallModel && (
        <>
          <button
            type="button"
            className="advanced"
            aria-expanded={advanced}
            onClick={() => setAdvanced(!advanced)}
          >
            <span>Advanced</span>
            <ChevronDown size={20} aria-hidden />
          </button>
          {advanced && (
            <div className="enter">
              <p className="hint">
                Predictions below these scores are ignored. Real falls can score under 10 %, so higher
                values may miss them.
              </p>
              <NumberField
                label="Lowest fall score"
                unit="%"
                value={Math.round(settings.minFallScore * 100)}
                min={1}
                max={100}
                step={1}
                onChange={(percent) => set({ minFallScore: percent / 100 })}
              />
              <NumberField
                label="Lowest lying score"
                unit="%"
                value={Math.round(settings.minLyingScore * 100)}
                min={1}
                max={100}
                step={1}
                onChange={(percent) => set({ minLyingScore: percent / 100 })}
              />
            </div>
          )}
        </>
      )}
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
