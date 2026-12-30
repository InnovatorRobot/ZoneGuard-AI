import { useEffect, useState } from 'react';
import { describeSource, notMonitoringReason } from '../shared/status';
import type { AppState } from '../shared/types';
import { api } from './api';
import { FolderOpen, Link, LoaderCircle, Mark, Play, TriangleAlert, Video } from './icons';
import { Button, type Choice, Choices, Field } from './ui';

type Kind = 'camera' | 'file' | 'stream';

const KINDS: Choice<Kind>[] = [
  { value: 'camera', label: 'Camera', icon: Video },
  { value: 'file', label: 'Video file', icon: FolderOpen },
  { value: 'stream', label: 'Stream address', icon: Link },
];
const FIELDS: Record<Kind, { label: string; placeholder: string }> = {
  camera: { label: 'Camera number', placeholder: '0' },
  file: { label: 'Path of the video', placeholder: 'Choose a video' },
  stream: { label: 'Stream address', placeholder: 'rtsp://…' },
};

const kindOf = (source: string): Kind =>
  /^\d+$/.test(source) ? 'camera' : source.includes('://') ? 'stream' : 'file';

export function StartScreen({ state }: { state: AppState }) {
  const [kind, setKind] = useState<Kind>('camera');
  // Each kind keeps its own text, so trying another one loses nothing.
  const [texts, setTexts] = useState<Record<Kind, string>>({ camera: '0', file: '', stream: '' });
  // The engine knows the last source, a moment after the window opened.
  useEffect(() => {
    if (!state.source) return;
    setKind(kindOf(state.source));
    setTexts((old) => ({ ...old, [kindOf(state.source)]: state.source }));
  }, [state.source]);
  const text = texts[kind];
  const setText = (value: string) => setTexts((old) => ({ ...old, [kind]: value }));

  const cameraWrong = kind === 'camera' && !/^\d*$/.test(text.trim());
  const ready =
    state.engine === 'ready' && state.canStart && !!text.trim() && !cameraWrong;
  const start = () => {
    if (ready) api.send('start', text);
  };
  const noModels = state.modelProblems.length > 0;

  return (
    <form
      className="start enter"
      onSubmit={(event) => {
        event.preventDefault();
        start();
      }}
    >
      <span className="start-logo">
        <Mark size={42} stroke={2.1} />
      </span>
      <h2>Choose what to monitor</h2>
      <p className="lead">Connect a camera, or open a video.</p>
      <Choices
        label="Source"
        look="tiles"
        size="large"
        value={kind}
        choices={KINDS}
        onChange={setKind}
      />
      <Field
        {...FIELDS[kind]}
        value={text}
        onChange={setText}
        inputMode={kind === 'camera' ? 'numeric' : 'text'}
        error={cameraWrong ? 'Use a number, for example 0' : ''}
        action={
          kind === 'file' ? (
            <Button
              label="Browse"
              size="large"
              onClick={() => {
                void api.chooseVideo().then((path) => path && setText(path));
              }}
            />
          ) : null
        }
      />
      <Button
        label={state.engine === 'starting' ? 'Loading…' : 'Start'}
        icon={Play}
        kind="primary"
        size="huge"
        disabled={!ready}
        onClick={start}
      />
      {noModels && (
        <div className="notice bad" role="alert">
          <TriangleAlert size={18} aria-hidden />
          <div>
            <strong>
              {state.canStart ? 'Falls are not recognised yet' : 'Fall detection needs its models'}
            </strong>
            <p>
              {state.canStart && 'People are found and followed, but no alerts will be raised. '}
              Put the right files in the models folder. Then open ZoneGuard again.
            </p>
            <ul>
              {state.modelProblems.map(({ path, reason }) => (
                <li key={path}>
                  {path}
                  <span>{reason || 'The file is missing'}</span>
                </li>
              ))}
            </ul>
            <Button
              label="Open folder"
              icon={FolderOpen}
              kind="on-card"
              onClick={() => api.send('openModels')}
            />
          </div>
        </div>
      )}
      {!noModels && notMonitoringReason(state) && (
        <div className="notice bad" role="alert">
          <TriangleAlert size={18} aria-hidden />
          <p>{notMonitoringReason(state)}</p>
        </div>
      )}
      {!noModels && state.startError && (
        <div className="notice bad" role="alert">
          <TriangleAlert size={18} aria-hidden />
          <p>{state.startError}</p>
        </div>
      )}
      {state.ended && (
        <p className="ended" role="status">
          The video has ended.
        </p>
      )}
    </form>
  );
}

export function Connecting({ state }: { state: AppState }) {
  return (
    <div className="connecting enter">
      <LoaderCircle className="spin" size={36} aria-hidden />
      <strong>Connecting to {describeSource(state.source)}</strong>
      <Button label="Cancel" onClick={() => api.send('stop')} />
    </div>
  );
}
