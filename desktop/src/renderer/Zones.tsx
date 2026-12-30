import { type ReactNode, useEffect, useState } from 'react';
import { zoneProblem } from '../shared/geometry';
import type { AppState, Zone, ZoneType } from '../shared/types';
import { api } from './api';
import { type Draft, draftOf, nameProblem, newDraft } from './draft';
import type { Toast } from './hooks';
import { Bed, CircleSlash2, Eye, EyeOff, Minus, Move, Pencil, Pentagon, Plus, Timer, Trash2, TriangleAlert } from './icons';
import { Button, type Choice, Choices, Empty, Field, Switch } from './ui';

const TYPES: Choice<ZoneType>[] = [
  { value: 'monitor', label: 'Monitor', icon: Eye },
  { value: 'noEntry', label: 'No entry', icon: CircleSlash2 },
  { value: 'timeLimit', label: 'Time limit', icon: Timer },
  { value: 'rest', label: 'Rest area', icon: Bed },
  { value: 'ignore', label: 'Ignore', icon: EyeOff },
];
const HINTS: Record<ZoneType, string> = {
  monitor: 'Falls and long lying raise alerts.',
  noEntry: 'Entering raises an alert, and so do falls.',
  timeLimit: 'Staying too long raises an alert, and so do falls.',
  rest: 'Lying down is normal here. Falls still raise alerts.',
  ignore: 'Nothing raises alerts here, not even falls.',
};

const NIGHT = { alertFrom: 22 * 60, alertTo: 6 * 60 };

const typeOf = (zone: Zone) => TYPES.find((type) => type.value === zone.type)!;

type Rules = Pick<Zone, 'type' | 'alertFrom' | 'alertTo' | 'maxStaySeconds'>;

const clock = (minutes: number) =>
  `${String(Math.floor(minutes / 60)).padStart(2, '0')}:${String(minutes % 60).padStart(2, '0')}`;

const MAX_MINUTES = 24 * 60;

/** Saved when it is finished: while typing 30, a limit of 3 could raise an alert. */
function LongestStay(props: { seconds: number; onChange: (seconds: number) => void }) {
  const { seconds, onChange } = props;
  const shown = String(Math.max(1, Math.round(seconds / 60)));
  const [text, setText] = useState(shown);
  useEffect(() => setText(shown), [shown]);
  const minutes = Number(text);
  const usable = Number.isInteger(minutes) && minutes >= 1 && minutes <= MAX_MINUTES;
  const save = () => {
    if (!usable) setText(shown);
    else if (text !== shown) onChange(minutes * 60);
  };
  return (
    <Field
      label="Longest stay in minutes"
      type="number"
      min={1}
      max={MAX_MINUTES}
      value={text}
      error={usable ? '' : `A whole number from 1 to ${MAX_MINUTES}`}
      onChange={setText}
      onBlur={save}
      onKeyDown={(event) => {
        if (event.key !== 'Enter') return;
        event.stopPropagation(); // Enter would finish a new zone without this number
        event.currentTarget.blur();
      }}
    />
  );
}

/** What the zone does, and when. */
function RuleChoice({ value, onChange }: { value: Rules; onChange: (part: Partial<Rules>) => void }) {
  const { type, alertFrom, alertTo } = value;
  const limited = alertFrom !== alertTo;
  // The same time twice would mean always, so it is not taken over.
  const time = (key: 'alertFrom' | 'alertTo', label: string, other: number) => (
    <Field
      label={label}
      type="time"
      required
      value={clock(value[key])}
      onChange={(text) => {
        const [hours, minutes] = text.split(':').map(Number);
        const minute = hours! * 60 + minutes!;
        if (Number.isInteger(minute) && minute !== other) onChange({ [key]: minute });
      }}
    />
  );
  return (
    <div className="zone-type">
      <span className="label">Type</span>
      <Choices
        label="Zone type"
        look="tiles"
        choices={TYPES}
        value={type}
        onChange={(next) => onChange({ type: next })}
      />
      <p className="hint">{HINTS[type]}</p>
      {type === 'timeLimit' && (
        <LongestStay
          seconds={value.maxStaySeconds}
          onChange={(maxStaySeconds) => onChange({ maxStaySeconds })}
        />
      )}
      {type === 'noEntry' && (
        <>
          <div className="zone-times">
            <span>Only at certain times</span>
            <Switch
              label="Only at certain times"
              on={limited}
              onChange={(on) => onChange(on ? NIGHT : { alertFrom: 0, alertTo: 0 })}
            />
          </div>
          {limited && (
            <>
              <div className="pair">
                {time('alertFrom', 'From', alertTo)}
                {time('alertTo', 'Until', alertFrom)}
              </div>
              <p className="hint">Falls raise alerts at any time.</p>
            </>
          )}
        </>
      )}
    </div>
  );
}

/** Saves the name when it is finished, and only if it can be used. */
function ZoneName({ zone, zones }: { zone: Zone; zones: Zone[] }) {
  const [name, setName] = useState(zone.name);
  useEffect(() => setName(zone.name), [zone.name]);
  const problem = nameProblem(name, zones, zone.id);
  const save = () => {
    if (problem) setName(zone.name);
    else if (name.trim() !== zone.name) change(zones, zone.id, { name: name.trim() });
  };
  return (
    <Field
      label="Name"
      value={name}
      maxLength={40}
      error={problem}
      onChange={setName}
      onBlur={save}
      onKeyDown={(event) => event.key === 'Enter' && event.currentTarget.blur()}
    />
  );
}

const change = (zones: Zone[], id: number, part: Partial<Zone>) =>
  api.send(
    'setZones',
    zones.map((zone) => (zone.id === id ? { ...zone, ...part } : zone)),
  );

export function Zones(props: {
  state: AppState;
  /** Zones are drawn on a picture, also on the last one after Stop. */
  hasPicture: boolean;
  selected: number | null;
  onSelect: (id: number | null) => void;
  onEdit: (draft: Draft) => void;
  onToast: (toast: Toast) => void;
}) {
  const { hasPicture, selected } = props;
  const { zones } = props.state;
  const needsPicture = hasPicture ? undefined : 'Start a camera or video first';

  const remove = (zone: Zone) => {
    const index = zones.indexOf(zone);
    api.send(
      'setZones',
      zones.filter((other) => other !== zone),
    );
    props.onSelect(null);
    props.onToast({
      text: `${zone.name} deleted`,
      undo: () => {
        // The list may have changed since.
        void api.getState().then(({ zones: now }) => {
          const name = nameProblem(zone.name, now, zone.id) ? newDraft(now).name : zone.name;
          api.send('setZones', now.toSpliced(index, 0, { ...zone, name }));
        });
      },
    });
  };

  const row = (zone: Zone): ReactNode => {
    const { icon: Icon, label } = typeOf(zone);
    const open = zone.id === selected;
    return (
      <li key={zone.id} className={`zone ${open ? 'open' : ''} ${zone.enabled ? 'on' : ''}`}>
        <div className="zone-row">
          <button
            type="button"
            aria-expanded={open}
            onClick={() => props.onSelect(open ? null : zone.id)}
          >
            <span className="round-icon">
              <Icon size={20} aria-hidden />
            </span>
            <span className="zone-text">
              <strong>{zone.name}</strong>
              <span>
                {label}
                {zone.type === 'noEntry' && zone.alertFrom !== zone.alertTo
                  ? `, ${clock(zone.alertFrom)}–${clock(zone.alertTo)}`
                  : ''}
                {zone.type === 'timeLimit' && `, ${Math.max(1, Math.round(zone.maxStaySeconds / 60))} min`}
                {zone.enabled ? '' : ', off'}
              </span>
            </span>
          </button>
          <Switch
            label={`${zone.name} zone`}
            on={zone.enabled}
            onChange={(enabled) => change(zones, zone.id, { enabled })}
          />
        </div>
        {open && (
          <div className="zone-details enter">
            <ZoneName zone={zone} zones={zones} />
            <RuleChoice value={zone} onChange={(part) => change(zones, zone.id, part)} />
            <div className="pair">
              <Button
                label="Edit shape"
                icon={Pencil}
                kind="on-card"
                disabled={!hasPicture}
                {...(needsPicture && { title: needsPicture })}
                onClick={() => props.onEdit(draftOf(zone))}
              />
              <Button label="Delete" icon={Trash2} kind="on-card" onClick={() => remove(zone)} />
            </div>
          </div>
        )}
      </li>
    );
  };

  return (
    <>
      {zones.length === 0 ? (
        <Empty
          icon={Pentagon}
          title="No zones yet"
          text="The full picture is monitored. Add a zone to watch only part of it."
        />
      ) : (
        <ul className="scroll zones" aria-label="Zones">
          {zones.map(row)}
        </ul>
      )}
      <div className="panel-end">
        {needsPicture && <p className="hint">{needsPicture} to add a zone.</p>}
        <Button
          label="Add zone"
          icon={Plus}
          size="large"
          className="wide"
          disabled={!hasPicture}
          onClick={() => props.onEdit(newDraft(zones))}
        />
      </div>
    </>
  );
}

export function ZoneForm(props: { draft: Draft; zones: Zone[]; onChange: (draft: Draft) => void }) {
  const { draft, zones, onChange } = props;
  const problem = zoneProblem(draft.points);
  return (
    <div className="zone-form enter">
      <h2>{draft.id === 0 ? 'New zone' : 'Edit zone'}</h2>
      <Field
        label="Name"
        value={draft.name}
        maxLength={40}
        error={nameProblem(draft.name, zones, draft.id)}
        onChange={(name) => onChange({ ...draft, name })}
      />
      <RuleChoice value={draft} onChange={(part) => onChange({ ...draft, ...part })} />
      <hr />
      {problem ? (
        <div className="notice bad" role="alert">
          <TriangleAlert size={18} aria-hidden />
          <strong>{problem}</strong>
        </div>
      ) : draft.points.length < 3 ? (
        <p className="tip">Click the picture to add points. A zone needs at least three.</p>
      ) : (
        <ul className="tips">
          <li>
            <Move size={16} aria-hidden /> Drag a point to move it.
          </li>
          <li>
            <Plus size={16} aria-hidden /> Click a line to add a point.
          </li>
          <li>
            <Minus size={16} aria-hidden /> Right-click a point to remove it.
          </li>
        </ul>
      )}
    </div>
  );
}
