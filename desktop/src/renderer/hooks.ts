import { useCallback, useEffect, useRef, useState } from 'react';
import type { AppState, FrameDetails } from '../shared/types';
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

/** The newest picture of the current source. */
export function usePicture(sourceKey: string): Picture | null {
  const [picture, setPicture] = useState<(Picture & { key: string }) | null>(null);
  const key = useRef(sourceKey);
  key.current = sourceKey;
  useEffect(() => {
    let current: ImageBitmap | null = null;
    const stop = api.onFrame(async (details, jpeg) => {
      const from = key.current;
      const image = await createImageBitmap(new Blob([jpeg as BlobPart], { type: 'image/jpeg' }));
      const old = current;
      current = image;
      setPicture({ image, details, time: Date.now(), key: from });
      // Released once the new one is drawn; waiting for the garbage collector
      // would let the memory grow.
      setTimeout(() => old?.close(), 200);
    });
    return stop;
  }, []);
  return picture && picture.key === sourceKey ? picture : null;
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
