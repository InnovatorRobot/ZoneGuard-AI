import { useCallback, useEffect, useRef, useState } from 'react';
import type { AppState, CameraState, FrameDetails } from '../shared/types';
import { api } from './api';

export function useAppState(): AppState | null {
  const [state, setState] = useState<AppState | null>(null);
  useEffect(() => {
    let current = true;
    let newer = false;
    const stop = api.onState((value) => {
      newer = true;
      setState(value);
    });
    void api.getState().then((value) => {
      if (current && !newer) setState(value);
    });
    return () => {
      current = false;
      stop();
    };
  }, []);
  return state;
}

export interface Picture {
  image: ImageBitmap;
  details: FrameDetails;
  /** When it was shown, in Unix milliseconds. */
  time: number;
}

/** The newest picture of each camera, by its number. */
export function usePictures(cameras: CameraState[]): (camera: CameraState) => Picture | null {
  const [pictures, setPictures] = useState(new Map<number, Picture & { key: string }>());
  const known = useRef(cameras);
  known.current = cameras;
  useEffect(() => {
    const current = new Map<number, ImageBitmap>();
    return api.onFrame(async (id, details, jpeg) => {
      const from = known.current.find((camera) => camera.id === id)?.sourceKey;
      const image = await createImageBitmap(new Blob([jpeg as BlobPart], { type: 'image/jpeg' }));
      if (from === undefined || !known.current.some((camera) => camera.id === id)) {
        image.close(); // the camera was removed
        return;
      }
      const old = current.get(id);
      current.set(id, image);
      setPictures((all) => new Map(all).set(id, { image, details, time: Date.now(), key: from }));
      // Released once the new one is drawn; waiting for the garbage collector
      // would let the memory grow.
      setTimeout(() => old?.close(), 200);
    });
  }, []);
  return (camera) => {
    const picture = pictures.get(camera.id);
    return picture && picture.key === camera.sourceKey ? picture : null;
  };
}

export function useSize(): [(element: HTMLElement | null) => void, { width: number; height: number }] {
  const [size, setSize] = useState({ width: 0, height: 0 });
  const observer = useRef<ResizeObserver | null>(null);
  const ref = useCallback((element: HTMLElement | null) => {
    observer.current?.disconnect();
    if (!element) return;
    observer.current = new ResizeObserver(([entry]) => {
      if (entry) setSize({ width: entry.contentRect.width, height: entry.contentRect.height });
    });
    observer.current.observe(element);
  }, []);
  return [ref, size];
}

export interface Toast {
  text: string;
  undo?: () => void;
}

export function useToast(): [Toast | null, (toast: Toast | null) => void] {
  const [toast, setToast] = useState<Toast | null>(null);
  useEffect(() => {
    if (!toast) return;
    const timer = setTimeout(() => setToast(null), toast.undo ? 8000 : 2600);
    return () => clearTimeout(timer);
  }, [toast]);
  return [toast, setToast];
}
