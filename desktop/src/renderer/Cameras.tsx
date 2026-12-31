import { useEffect, useRef } from 'react';
import { cameraMode, describeSource, MAX_CAMERAS } from '../shared/status';
import type { AppState, CameraState } from '../shared/types';
import { api } from './api';
import type { Picture } from './hooks';
import { Plus, VideoOff } from './icons';

type Pictures = (camera: CameraState) => Picture | null;

/** What a small picture says about its camera, in a word or two. */
function statusOf(camera: CameraState, picture: Picture | null): { look: string; text: string } {
  switch (cameraMode(camera)) {
    case 'lost':
      return { look: 'lost', text: camera.cameraLost ? 'reconnecting…' : 'not monitored' };
    case 'connecting':
      return { look: 'lost', text: 'connecting…' };
    case 'stopped':
      return camera.startError ? { look: 'lost', text: 'did not start' } : { look: 'off', text: 'stopped' };
    case 'zonesOff':
      return { look: 'lost', text: 'zones off' };
    case 'slow':
      return { look: 'lost', text: 'slow video' };
    case 'monitoring': {
      const people = picture?.details.people.length ?? 0;
      return { look: 'good', text: people === 0 ? 'nobody' : people === 1 ? '1 person' : `${people} people` };
    }
  }
}

function Tile(props: { state: AppState; camera: CameraState; picture: Picture | null }) {
  const { state, camera, picture } = props;
  const canvas = useRef<HTMLCanvasElement>(null);
  const image = camera.phase === 'running' ? picture?.image : undefined;
  useEffect(() => {
    const element = canvas.current;
    if (!element || !image) return;
    element.width = image.width;
    element.height = image.height;
    element.getContext('2d')?.drawImage(image, 0, 0);
  }, [image]);

  const alarm = state.alerts.some((alert) => alert.status === 'open' && alert.cameraId === camera.id);
  const { look, text } = statusOf(camera, picture);
  const lost = cameraMode(camera) === 'lost';
  return (
    <button
      type="button"
      className={`camera ${alarm ? 'alarm' : look} ${lost ? 'faded' : ''}`}
      aria-current={state.shown === camera.id}
      aria-label={`${camera.name}, ${alarm ? 'alert, ' : ''}${text}`}
      title={describeSource(camera.source)}
      onClick={() => api.send('look', camera.id)}
    >
      {image ? <canvas ref={canvas} /> : <VideoOff size={28} aria-hidden />}
      <span className="camera-tag">
        <i aria-hidden />
        <strong>{camera.name}</strong>
        <span>{alarm ? 'alert' : text}</span>
      </span>
    </button>
  );
}

function Tiles({ state, pictures }: { state: AppState; pictures: Pictures }) {
  return (
    <>
      {state.cameras.map((camera) => (
        <Tile key={camera.id} state={state} camera={camera} picture={pictures(camera)} />
      ))}
      {state.cameras.length < MAX_CAMERAS && (
        <button type="button" className="camera add" onClick={() => api.send('addCamera')}>
          <Plus size={18} aria-hidden />
          Add camera
        </button>
      )}
    </>
  );
}

/** All cameras side by side. */
export function CameraGrid(props: { state: AppState; pictures: Pictures }) {
  const places = Math.min(props.state.cameras.length + 1, MAX_CAMERAS);
  return (
    <main className={`camera-grid ${places > 4 ? 'three' : ''}`} aria-label="All cameras">
      <Tiles {...props} />
    </main>
  );
}

/** The cameras below the one that is shown large. */
export function CameraStrip(props: { state: AppState; pictures: Pictures }) {
  return (
    <nav className="camera-strip" aria-label="Cameras">
      <Tiles {...props} />
    </nav>
  );
}
