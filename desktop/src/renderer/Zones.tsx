import { type ReactNode, useEffect, useState } from 'react';
import { zoneProblem } from '../shared/geometry';
import type { CameraView, Zone, ZoneType } from '../shared/types';
import { api } from './api';
import { type Draft, draftOf, nameProblem, newDraft } from './draft';
import type { Toast } from './hooks';
import { Bed, CircleSlash2, Eye, EyeOff, Minus, Move, Pencil, Pentagon, Plus, Timer, Trash2, TriangleAlert, UserSearch } from './icons';
import { Button, type Choice, Choices, Empty, Field, Switch } from './ui';

const TYPES: Choice<ZoneType>[] = [
  { value: 'monitor', label: 'Monitor', icon: Eye },
  { value: 'noEntry', label: 'No entry', icon: CircleSlash2 },
  { value: 'timeLimit', label: 'Time limit', icon: Timer },
  { value: 'absence', label: 'Nobody seen', icon: UserSearch },
  { value: 'rest', label: 'Rest area', icon: Bed },
  { value: 'ignore', label: 'Ignore', icon: EyeOff },
];
const HINTS: Record<ZoneType, string> = {
  monitor: 'Falls and long lying raise alerts.',
  noEntry: 'Entering raises an alert, and so do falls.',
  timeLimit: 'Staying too long raises an alert, and so do falls.',
  absence: 'Nobody here for too long raises an alert, and so do falls. Best drawn around the whole room.',
  rest: 'Lying down is normal here. Falls still raise alerts.',
  ignore: 'Nothing raises alerts here, not even falls.',
};

const NIGHT = { alertFrom: 22 * 60, alertTo: 6 * 60 };
const DAY = { alertFrom: 8 * 60, alertTo: 22 * 60 };

const typeOf = (zone: Zone) => TYPES.find((type) => type.value === zone.type)!;

type Rules = Pick<Zone, 'type' | 'alertFrom' | 'alertTo' | 'maxStaySeconds' | 'maxAbsenceSeconds'>;

const clock = (minutes: number) =>
  `${String(Math.floor(minutes / 60)).padStart(2, '0')}:${String(minutes % 60).padStart(2, '0')}`;

/** How long something may take: a zone in minutes, or in hours with decimals. */
const UNITS = {
  minutes: { seconds: 60, min: 1, max: 24 * 60, whole: true },
  hours: { seconds: 60 * 60, min: 0.1, max: 7 * 24, whole: false },
};
type Unit = keyof typeof UNITS;

const inUnit = (seconds: number, unit: Unit) => {
  const { seconds: size, min, whole } = UNITS[unit];
  const value = seconds / size;
  return String(Math.max(min, whole ? Math.round(value) : Math.round(value * 100) / 100));
};

/** Saved when it is finished: while typing 30, a limit of 3 could raise an alert. */
function Duration(props: { label: string; unit: Unit; seconds: number; onChange: (seconds: number) => void }) {
  const { min, max, whole, seconds: size } = UNITS[props.unit];
  const shown = inUnit(props.seconds, props.unit);
  const [text, setText] = useState(shown);
  useEffect(() => setText(shown), [shown]);
  const value = Number(text);
  const usable = value >= min && value <= max && (!whole || Number.isInteger(value));
  const save = () => {
    if (!usable) setText(shown);
    else if (text !== shown) props.onChange(Math.round(value * size));
  };
  return (
    <Field
      label={props.label}
      type="number"
      min={min}
      max={max}
      step={whole ? 1 : 'any'}
      value={text}
      error={usable ? '' : `A ${whole ? 'whole ' : ''}number from ${min} to ${max}`}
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

/** The rule of a zone in a few characters, for the list. */
function shortRule(zone: Zone): string {
  const { type, alertFrom, alertTo } = zone;
  const parts: string[] = [];
  if (type === 'timeLimit') parts.push(`${inUnit(zone.maxStaySeconds, 'minutes')} min`);
  if (type === 'absence') parts.push(`${inUnit(zone.maxAbsenceSeconds, 'hours')} h`);
  if ((type === 'noEntry' || type === 'absence') && alertFrom !== alertTo)
    parts.push(`${clock(alertFrom)}–${clock(alertTo)}`);
  return parts.map((part) => `, ${part}`).join('');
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
        <Duration
          label="Longest stay in minutes"
          unit="minutes"
          seconds={value.maxStaySeconds}
          onChange={(maxStaySeconds) => onChange({ maxStaySeconds })}
        />
      )}
      {type === 'absence' && (
        <Duration
          label="Alert after how many hours"
          unit="hours"
          seconds={value.maxAbsenceSeconds}
          onChange={(maxAbsenceSeconds) => onChange({ maxAbsenceSeconds })}
        />
      )}
      {(type === 'noEntry' || type === 'absence') && (
        <>
          <div className="zone-times">
            <span>Only at certain times</span>
            <Switch
              label="Only at certain times"
              on={limited}
              onChange={(on) => onChange(!on ? { alertFrom: 0, alertTo: 0 } : type === 'absence' ? DAY : NIGHT)}
            />
          </div>
          {limited && (
            <>
              <div className="pair">
                {time('alertFrom', 'From', alertTo)}
                {time('alertTo', 'Until', alertFrom)}
              </div>
              <p className="hint">
                {type === 'absence' && 'The time starts from zero every day. '}
                Falls raise alerts at any time.
              </p>
            </>
          )}
        </>
      )}
    </div>
  );
}

/** Saves the name when it is finished, and only if it can be used. */
function ZoneName(props: { camera: number; zone: Zone; zones: Zone[] }) {
  const { camera, zone, zones } = props;
  const [name, setName] = useState(zone.name);
  useEffect(() => setName(zone.name), [zone.name]);
  const problem = nameProblem(name, zones, zone.id);
  const save = () => {
    if (problem) setName(zone.name);
    else if (name.trim() !== zone.name) change(camera, zones, zone.id, { name: name.trim() });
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

const change = (camera: number, zones: Zone[], id: number, part: Partial<Zone>) =>
  api.send(
    'setZones',
    camera,
    zones.map((zone) => (zone.id === id ? { ...zone, ...part } : zone)),
  );

export function Zones(props: {
  state: CameraView;
  /** Zones are drawn on a picture, also on the last one after Stop. */
  hasPicture: boolean;
  selected: number | null;
  onSelect: (id: number | null) => void;
  onEdit: (draft: Draft) => void;
  onToast: (toast: Toast) => void;
}) {
  const { hasPicture, selected } = props;
  const { id: camera, name, cameras, zones } = props.state;
  const needsPicture = hasPicture ? undefined : 'Start a camera or video first';

  const remove = (zone: Zone) => {
    const index = zones.indexOf(zone);
    api.send(
      'setZones',
      camera,
      zones.filter((other) => other !== zone),
    );
    props.onSelect(null);
    props.onToast({
      text: `${zone.name} deleted`,
      undo: () => {
        // The list may have changed since.
        void api.getState().then((state) => {
          const now = state.cameras.find(({ id }) => id === camera)?.zones;
          if (!now) return;
          const free = nameProblem(zone.name, now, zone.id) ? newDraft(now).name : zone.name;
          api.send('setZones', camera, now.toSpliced(index, 0, { ...zone, name: free }));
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
                {shortRule(zone)}
                {zone.enabled ? '' : ', off'}
              </span>
            </span>
          </button>
          <Switch
            label={`${zone.name} zone`}
            on={zone.enabled}
            onChange={(enabled) => change(camera, zones, zone.id, { enabled })}
          />
        </div>
        {open && (
          <div className="zone-details enter">
            <ZoneName camera={camera} zone={zone} zones={zones} />
            <RuleChoice value={zone} onChange={(part) => change(camera, zones, zone.id, part)} />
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
      {cameras.length > 1 && (
        <p className="zones-of">
          Zones of <strong>{name}</strong>
        </p>
      )}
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
