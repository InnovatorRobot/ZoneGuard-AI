import { contextBridge, ipcRenderer, type IpcRendererEvent } from 'electron';
import type { Api } from '../shared/types';

function listen<T extends unknown[]>(channel: string, listener: (...args: T) => void): () => void {
  const wrapped = (_event: IpcRendererEvent, ...args: unknown[]) => listener(...(args as T));
  ipcRenderer.on(channel, wrapped);
  return () => ipcRenderer.removeListener(channel, wrapped);
}

const api: Api = {
  view: process.argv.includes('--zoneguard-view=mini') ? 'mini' : 'main',
  getState: () => ipcRenderer.invoke('state'),
  onState: (listener) => listen('state', listener),
  onFrame: (listener) => {
    const stop = listen('frame', (details: Parameters<typeof listener>[0], jpeg: Uint8Array) => {
      void listener(details, jpeg).finally(() => ipcRenderer.send('frame-done'));
    });
    // A picture sent before anybody listens would be lost, and nothing would
    // ask for the next one.
    ipcRenderer.send('frames-wanted');
    return stop;
  },
  onAlarm: (listener) => listen('alarm', listener),
  onMaximized: (listener) => listen('maximized', listener),
  send: (command, ...args) => ipcRenderer.send('command', command, args),
  chooseVideo: () => ipcRenderer.invoke('choose-video'),
  savedPicture: (id) => ipcRenderer.invoke('saved-picture', id),
};

contextBridge.exposeInMainWorld('zoneguard', api);
