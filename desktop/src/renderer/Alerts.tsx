import type { LucideIcon } from 'lucide-react';
import type { AlertKind, AppState } from '../shared/types';
import { api } from './api';
import { Bell, BellRing, CircleCheck, PersonFalling, PersonLying, VideoOff } from './icons';
import { clock } from './TitleBar';
import { Button, Empty } from './ui';

const ICONS: Record<AlertKind, LucideIcon> = {
  fall: PersonFalling,
  ground: PersonLying,
  offline: VideoOff,
  test: BellRing,
};

export function Alerts({ state }: { state: AppState }) {
  const { alerts } = state;
  if (alerts.length === 0) {
    return (
      <Empty
        icon={Bell}
        title="No alerts yet"
        text="Falls and people on the ground appear here."
      />
    );
  }
  return (
    <>
      <ul className="scroll alerts" aria-label="Alerts, newest first">
        {alerts.map((alert) => {
          const Icon = ICONS[alert.kind];
          return (
            <li key={alert.id} className={`alert enter ${alert.status} ${alert.kind}`}>
              <span className="round-icon">
                <Icon size={21} aria-hidden />
              </span>
              <div>
                <div className="alert-title">
                  <strong>{alert.title}</strong>
                  <time dateTime={new Date(alert.time).toISOString()}>{clock(alert.time)}</time>
                </div>
                <p>{alert.detail}</p>
                {alert.status === 'open' && <p className="unseen">Not acknowledged</p>}
                {alert.status === 'acknowledged' && (
                  <p className="seen">
                    <CircleCheck size={14} aria-hidden />
                    Acknowledged
                  </p>
                )}
              </div>
            </li>
          );
        })}
      </ul>
      <div className="panel-end">
        <Button
          label="Clear list"
          kind="quiet"
          disabled={alerts.every((alert) => alert.status === 'open')}
          onClick={() => api.send('clearAlerts')}
        />
      </div>
    </>
  );
}
