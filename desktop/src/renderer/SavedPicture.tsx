import { useEffect, useRef, useState } from 'react';
import type { Alert } from '../shared/types';
import { api } from './api';
import { X } from './icons';
import { clock, dayOf } from './TitleBar';
import { IconButton } from './ui';

/** The picture of an old alert, in front of the camera picture. */
export function SavedPicture({ alert, onClose }: { alert: Alert; onClose: () => void }) {
  const canvas = useRef<HTMLCanvasElement>(null);
  const [missing, setMissing] = useState(false);

  useEffect(() => {
    let current = true;
    setMissing(false);
    void (async () => {
      const jpeg = await api.savedPicture(alert.id);
      if (!jpeg) throw new Error('No picture');
      const image = await createImageBitmap(new Blob([jpeg as BlobPart], { type: 'image/jpeg' }));
      const element = canvas.current;
      if (current && element) {
        element.width = image.width;
        element.height = image.height;
        element.getContext('2d')!.drawImage(image, 0, 0);
      }
      image.close();
    })().catch(() => current && setMissing(true));
    return () => {
      current = false;
    };
  }, [alert.id]);

  const when = `${dayOf(alert.time)} ${clock(alert.time)}`;
  return (
    <div className="saved-picture">
      {missing ? (
        <p>This picture no longer exists.</p>
      ) : (
        <canvas ref={canvas} role="img" aria-label={`${alert.title}, ${when}`} />
      )}
      <div className="floating">
        <span>Saved picture, {when}</span>
        <IconButton label="Close picture" icon={X} onClick={onClose} />
      </div>
    </div>
  );
}
