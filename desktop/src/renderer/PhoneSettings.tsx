import { useEffect, useState } from 'react';
import type { AppState } from '../shared/types';
import { api } from './api';
import { Copy, RefreshCw, Smartphone } from './icons';
import { clock } from './TitleBar';
import { Button, Field, Switch } from './ui';

export function PhoneSettings({ state }: { state: AppState }) {
  const { phone, phoneStatus } = state;
  const [server, setServer] = useState(phone.server);
  const [copied, setCopied] = useState(false);
  useEffect(() => setServer(phone.server), [phone.server]);
  useEffect(() => setCopied(false), [phone.topic]);

  return (
    <>
      <span className="label">Phone</span>
      <div className="setting">
        <Smartphone size={20} aria-hidden />
        <span>Send alerts to a phone</span>
        <Switch
          label="Send alerts to a phone"
          on={phone.on}
          onChange={(on) => api.send('setPhone', { on })}
        />
      </div>
      {!phone.on ? (
        <p className="hint">
          Uses the free ntfy app. The type, camera name, zone and time of an alert then go over the internet.
        </p>
      ) : (
        <div className="phone enter">
          <ol>
            <li>Install the app “ntfy” on the phone.</li>
            <li>
              Subscribe to this topic there:
              <code>{phone.topic}</code>
            </li>
            {phone.server !== 'https://ntfy.sh' && <li>Choose your own server there as well.</li>}
            <li>Press “Send test alert” above.</li>
          </ol>
          <div className="pair">
            <Button
              label={copied ? 'Copied' : 'Copy topic'}
              icon={Copy}
              onClick={() => {
                api.send('copyTopic');
                setCopied(true);
              }}
            />
            <Button label="New topic" icon={RefreshCw} onClick={() => api.send('newTopic')} />
          </div>
          <p className="hint">Anyone who knows the topic can read the alerts. Only tell people you trust.</p>
          <Field
            label="Server"
            value={server}
            onChange={setServer}
            onBlur={() => {
              api.send('setPhone', { server });
              setServer(phone.server); // unless it is accepted
            }}
            onKeyDown={(event) => event.key === 'Enter' && event.currentTarget.blur()}
          />
          <p role="status" className={`hint ${phoneStatus.problem ? 'warning' : ''}`}>
            {phoneStatus.problem ||
              (phoneStatus.sentAt
                ? `Sent at ${clock(phoneStatus.sentAt)}. Check that it arrived on the phone.`
                : 'Nothing sent yet.')}
          </p>
        </div>
      )}
    </>
  );
}
