import type { LucideIcon } from 'lucide-react';
import { type InputHTMLAttributes, type ReactNode, useEffect, useId, useState } from 'react';

interface ButtonProps {
  label: string;
  icon?: LucideIcon;
  kind?: 'neutral' | 'primary' | 'quiet' | 'on-card' | 'on-alarm';
  size?: 'small' | 'normal' | 'large' | 'huge';
  className?: string;
  disabled?: boolean;
  title?: string;
  onClick: () => void;
}

export function Button(props: ButtonProps) {
  const { label, icon: Icon, kind = 'neutral', size = 'normal', className = '' } = props;
  return (
    <button
      type="button"
      className={`button ${kind} ${size} ${Icon ? 'with-icon' : ''} ${className}`}
      disabled={props.disabled}
      title={props.title}
      onClick={props.onClick}
    >
      {Icon && <Icon size={18} aria-hidden />}
      <span>{label}</span>
    </button>
  );
}

export function IconButton(props: {
  label: string;
  icon: LucideIcon;
  onClick: () => void;
  iconSize?: number;
  className?: string;
  pressed?: boolean;
}) {
  const { label, icon: Icon, iconSize = 20, className = '' } = props;
  return (
    <button
      type="button"
      className={`icon-button ${className}`}
      aria-label={label}
      aria-pressed={props.pressed}
      title={label}
      onClick={props.onClick}
    >
      <Icon size={iconSize} aria-hidden />
    </button>
  );
}

export function Switch(props: { label: string; on: boolean; onChange: (on: boolean) => void }) {
  return (
    <button
      type="button"
      role="switch"
      className="switch"
      aria-checked={props.on}
      aria-label={props.label}
      onClick={() => props.onChange(!props.on)}
    >
      <span />
    </button>
  );
}

export interface Choice<T extends string> {
  value: T;
  label: string;
  icon: LucideIcon;
  badge?: number;
}

/** One of a few choices, moved through with the arrow keys like radio buttons. */
export function Choices<T extends string>(props: {
  label: string;
  look: 'tiles' | 'segments';
  size?: 'large' | 'small';
  value: T;
  choices: Choice<T>[];
  onChange: (value: T) => void;
}) {
  const { choices, value, look } = props;
  const move = (step: number, list: HTMLElement) => {
    const index = choices.findIndex((choice) => choice.value === value);
    const next = (index + step + choices.length) % choices.length;
    props.onChange(choices[next]!.value);
    (list.children[next] as HTMLElement).focus();
  };
  return (
    <div
      role="radiogroup"
      aria-label={props.label}
      className={`${look} ${props.size ?? ''}`}
      onKeyDown={(event) => {
        const step = { ArrowRight: 1, ArrowDown: 1, ArrowLeft: -1, ArrowUp: -1 }[event.key];
        if (!step) return;
        event.preventDefault();
        move(step, event.currentTarget);
      }}
    >
      {choices.map(({ value: own, label, icon: Icon, badge }) => (
        <button
          key={own}
          type="button"
          role="radio"
          aria-checked={own === value}
          tabIndex={own === value ? 0 : -1}
          onClick={() => props.onChange(own)}
        >
          <Icon size={look === 'segments' ? 18 : props.size === 'large' ? 24 : 21} aria-hidden />
          <span>{label}</span>
          {!!badge && <span className="badge">{badge}</span>}
        </button>
      ))}
    </div>
  );
}

type InputProps = Omit<InputHTMLAttributes<HTMLInputElement>, 'onChange' | 'value'>;

export function Field(
  props: InputProps & {
    label: string;
    value: string;
    error?: string;
    action?: ReactNode;
    onChange: (value: string) => void;
  },
) {
  const { label, error, action, onChange, ...input } = props;
  const id = useId();
  return (
    <div className="field">
      <label htmlFor={id}>{label}</label>
      <div className="field-row">
        <input
          type="text"
          id={id}
          spellCheck={false}
          autoComplete="off"
          aria-invalid={!!error}
          aria-describedby={error ? `${id}-error` : undefined}
          {...input}
          onChange={(event) => onChange(event.target.value)}
        />
        {action}
      </div>
      {error && (
        <p id={`${id}-error`} className="field-error">
          {error}
        </p>
      )}
    </div>
  );
}

/** A text that is used when it is complete, not after every key. Empty means the old one. */
export function NameField(props: {
  label: string;
  value: string;
  action?: ReactNode;
  onChange: (value: string) => void;
}) {
  const { value } = props;
  const [text, setText] = useState(value);
  useEffect(() => setText(value), [value]);
  return (
    <Field
      label={props.label}
      value={text}
      maxLength={40}
      action={props.action}
      onChange={setText}
      onBlur={() => {
        const wanted = text.trim();
        if (wanted && wanted !== value) props.onChange(wanted);
        else setText(value);
      }}
      onKeyDown={(event) => event.key === 'Enter' && event.currentTarget.blur()}
    />
  );
}

/** A number that is used when it is complete, not after every key. */
export function NumberField(props: {
  label: string;
  unit: string;
  value: number;
  min: number;
  max: number;
  step: number;
  onChange: (value: number) => void;
}) {
  const { value, min, max, step } = props;
  const [text, setText] = useState(String(value));
  useEffect(() => setText(String(value)), [value]);
  const digits = step < 1 ? 1 : 0;

  const use = (wanted: number) => {
    const number = Number(Math.max(min, Math.min(max, wanted)).toFixed(digits));
    setText(String(number));
    if (number !== value) props.onChange(number);
  };
  const finish = () => {
    const number = Number.parseFloat(text.replace(',', '.'));
    if (Number.isFinite(number)) use(number);
    else setText(String(value));
  };
  return (
    <label className="number">
      <span>{props.label}</span>
      <span className="number-box">
        <input
          type="text"
          inputMode="decimal"
          role="spinbutton"
          aria-valuenow={value}
          aria-valuemin={min}
          aria-valuemax={max}
          value={text}
          onChange={(event) => setText(event.target.value.replace(/[^0-9.,]/g, '').slice(0, 5))}
          onBlur={finish}
          onKeyDown={(event) => {
            if (event.key === 'Enter') finish();
            const direction = { ArrowUp: 1, ArrowDown: -1 }[event.key];
            if (!direction) return;
            event.preventDefault();
            use(value + direction * step);
          }}
        />
        <span aria-hidden>{props.unit}</span>
      </span>
    </label>
  );
}

export function Empty(props: { icon: LucideIcon; title: string; text: string }) {
  const { icon: Icon } = props;
  return (
    <div className="empty enter">
      <span className="round-icon">
        <Icon size={26} aria-hidden />
      </span>
      <strong>{props.title}</strong>
      <p>{props.text}</p>
    </div>
  );
}
