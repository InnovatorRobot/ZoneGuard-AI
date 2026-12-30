import type { LucideIcon } from 'lucide-react';
import { Fragment } from 'react';
import type { AlertKind, AppState } from '../shared/types';
import { api } from './api';
import { Bell, BellRing, CircleCheck, DoorOpen, Download, ImageIcon, PersonFalling, PersonLying, Trash2, VideoOff } from './icons';
import { clock, dayOf } from './TitleBar';
import { Button, Empty } from './ui';

const ICONS: Record<AlertKind, LucideIcon> = {
  fall: PersonFalling,
  ground: PersonLying,
  entry: DoorOpen,
  offline: VideoOff,
  test: BellRing,
};

export function Alerts(props: {
  state: AppState;
  /** The alert whose picture is shown. */
  shown: number | null;
  onShow: (id: number | null) => void;
}) {
  const { state, shown, onShow } = props;
  const { alerts } = state;
  if (alerts.length === 0) {
    return (
      <Empty
        icon={Bell}
        title="No alerts yet"
        text="Falls, people on the ground and forbidden entries appear here."
      />
    );
  }
  return (
    <>
      <ul className="scroll alerts" aria-label="Alerts, newest first">
        {alerts.map((alert, index) => {
          const Icon = ICONS[alert.kind];
          const day = dayOf(alert.time);
          const newDay = index === 0 || day !== dayOf(alerts[index - 1]!.time);
          return (
            <Fragment key={alert.id}>
              {newDay && <li className="day">{day}</li>}
              <li className={`alert enter ${alert.status} ${alert.kind}`}>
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
                      {alert.falseAlarm ? 'False alarm' : 'Acknowledged'}
                    </p>
                  )}
                  {alert.status !== 'info' && (
                    <div className="alert-actions">
                      {alert.picture && (
                        <Button
                          label={shown === alert.id ? 'Hide' : 'Picture'}
                          icon={ImageIcon}
                          size="small"
                          onClick={() => onShow(shown === alert.id ? null : alert.id)}
                        />
                      )}
                      <Button
                        label={alert.falseAlarm ? 'It was real' : 'False alarm'}
                        size="small"
                        onClick={() => api.send('markFalseAlarm', alert.id, !alert.falseAlarm)}
                      />
                    </div>
                  )}
                </div>
              </li>
            </Fragment>
          );
        })}
      </ul>
      <div className="panel-end side-by-side">
        <Button
          label="Export"
          icon={Download}
          kind="quiet"
          onClick={() => api.send('exportAlerts')}
        />
        <Button
          label="Delete all"
          icon={Trash2}
          kind="quiet"
          disabled={alerts.every((alert) => alert.status === 'open')}
          onClick={() => api.send('deleteAlerts')}
        />
      </div>
    </>
  );
}
