import type { LucideIcon } from 'lucide-react';
import { coverageOf, describeSource, modeOf, notMonitoringReason } from '../shared/status';
import type { Alert, AppState, ZoneType } from '../shared/types';
import { api } from './api';
import {
  ALERT_ICONS,
  Check,
  Eye,
  EyeOff,
  LoaderCircle,
  Mark,
  Maximize2,
  Minus,
  PictureInPicture2,
  SettingsIcon,
  Square,
  TriangleAlert,
  VideoOff,
  X,
} from './icons';
import { Button, IconButton } from './ui';

export const clock = (time: number) =>
  new Date(time).toLocaleTimeString('en-GB', { hour12: false });

/** 'Today', 'Yesterday' or the date. */
export function dayOf(time: number): string {
  const day = new Date(time).toDateString();
  const yesterday = new Date();
  yesterday.setDate(yesterday.getDate() - 1);
  if (day === new Date().toDateString()) return 'Today';
  if (day === yesterday.toDateString()) return 'Yesterday';
  return new Date(time).toLocaleDateString('en-GB', { day: 'numeric', month: 'long', year: 'numeric' });
}

const moment = (time: number) => {
  const day = dayOf(time);
  return day === 'Today' ? clock(time) : `${day} ${clock(time)}`;
};

function Message(props: { icon: LucideIcon; title: string; detail: string }) {
  const { icon: Icon } = props;
  return (
    <div className="message enter" role="alert">
      <Icon size={26} aria-hidden />
      <div>
        <strong>{props.title}</strong>
        <span title={props.detail}>{props.detail}</span>
      </div>
    </div>
  );
}

function alarmDetail(open: Alert[], state: AppState, mini: boolean): string {
  const newest = open[0]!;
  if (mini) return newest.detail.split(', Person')[0]!;
  const more = open.length > 1 ? `, and ${open.length - 1} more` : '';
  const reason = notMonitoringReason(state);
  return `${newest.detail}, ${moment(newest.time)}${more}${reason ? `. Not monitoring: ${reason}` : ''}`;
}

function summary(state: AppState): string {
  const name = describeSource(state.source);
  const on = state.zones.filter((zone) => zone.enabled);
  if (coverageOf(state.zones) === 'zones') {
    return `${name}, ${on.length} ${on.length === 1 ? 'zone' : 'zones'} on`;
  }
  const except = on.some((zone) => zone.type === 'ignore') ? ' except ignored areas' : '';
  const count = (type: ZoneType, one: string, many: string) => {
    const { length } = on.filter((zone) => zone.type === type);
    return length ? `, ${length} ${length === 1 ? one : many}` : '';
  };
  const closed = count('noEntry', 'no-entry zone', 'no-entry zones');
  const limited = count('timeLimit', 'time limit', 'time limits');
  const absence = count('absence', 'absence check', 'absence checks');
  return `${name}, full picture${except}${closed}${limited}${absence}`;
}

function Status({ state, mini }: { state: AppState; mini: boolean }) {
  const pill = (kind: string, Icon: LucideIcon, label: string, detail: string) => (
    <>
      <span role="status" className={`pill ${kind}`}>
        <Icon size={16} aria-hidden />
        <span>{label}</span>
      </span>
      {!mini && <span className="summary">{detail}</span>}
    </>
  );
  switch (modeOf(state)) {
    case 'alarm': {
      const open = state.alerts.filter((alert) => alert.status === 'open');
      const { kind, title } = open[0]!;
      return (
        <Message
          icon={ALERT_ICONS[kind]}
          title={title}
          detail={alarmDetail(open, state, mini)}
        />
      );
    }
    case 'lost':
      return (
        <Message
          icon={state.cameraLost ? VideoOff : TriangleAlert}
          title="Not monitoring"
          detail={notMonitoringReason(state)}
        />
      );
    case 'stopped':
      return pill('', Square, 'Stopped', 'Nobody is being monitored');
    case 'connecting':
      return pill('busy', LoaderCircle, 'Connecting…', '');
    case 'zonesOff':
      return pill('warning', EyeOff, 'All zones off', 'No alerts will be raised');
    case 'zonesOnly':
      return pill(
        'warning',
        TriangleAlert,
        'Watching zones only',
        'Falls are not recognised: the action model is missing or does not fit',
      );
    case 'slow':
      return pill(
        'warning',
        TriangleAlert,
        'Monitoring, slow video',
        `Only ${state.slowFps.toFixed(1)} pictures per second, so falls may be missed`,
      );
    case 'monitoring':
      return pill('good', Eye, 'Monitoring', summary(state));
  }
}

export function TitleBar(props: {
  state: AppState;
  mini?: boolean;
  editing?: boolean;
  settingsOpen?: boolean;
  onSettings?: () => void;
}) {
  const { state, mini = false } = props;
  const mode = modeOf(state);
  const look = mode === 'alarm' || mode === 'lost' ? mode : 'calm';
  return (
    <header className={`title-bar ${look}`} data-mode={mode}>
      {!mini && (
        <h1>
          <Mark size={26} />
          ZoneGuard
        </h1>
      )}
      <Status state={state} mini={mini} />
      <div className="space" />
      {mode === 'alarm' && (
        <Button
          label="Acknowledge"
          icon={Check}
          kind="on-alarm"
          title="Stop the alarm sound and hide this message"
          onClick={() => api.send('acknowledge')}
        />
      )}
      {mini ? (
        <IconButton
          label="Back to full window"
          icon={Maximize2}
          iconSize={17}
          onClick={() => api.send('closeMini')}
        />
      ) : (
        <>
          {state.phase === 'running' && !props.editing && (
            <IconButton
              label="Mini window"
              icon={PictureInPicture2}
              onClick={() => api.send('openMini')}
            />
          )}
          <IconButton
            label="Settings"
            icon={SettingsIcon}
            pressed={props.settingsOpen ?? false}
            onClick={() => props.onSettings?.()}
          />
          {state.phase !== 'stopped' && (
            <Button label="Stop" icon={Square} onClick={() => api.send('stop')} />
          )}
          <div className="window-buttons">
            <IconButton
              label="Minimise"
              icon={Minus}
              iconSize={16}
              onClick={() => api.send('minimize')}
            />
            <IconButton
              label="Maximise"
              icon={Square}
              iconSize={12}
              onClick={() => api.send('toggleMaximize')}
            />
            <IconButton label="Close" icon={X} iconSize={16} onClick={() => api.send('close')} />
          </div>
        </>
      )}
    </header>
  );
}
