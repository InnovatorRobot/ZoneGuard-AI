import { BellRing, createLucideIcon, DoorOpen, type LucideIcon, Timer, UserSearch, VideoOff } from 'lucide-react';
import type { AlertKind } from '../shared/types';

export {
  Bed,
  Bell,
  BellRing,
  Check,
  CircleCheck,
  CircleSlash2,
  Copy,
  Eye,
  EyeOff,
  Download,
  FolderOpen,
  Image as ImageIcon,
  LayoutGrid,
  Link,
  LoaderCircle,
  Maximize2,
  Minus,
  Monitor,
  Moon,
  Move,
  Pencil,
  Pentagon,
  PersonStanding,
  PictureInPicture2,
  Play,
  Plus,
  RefreshCw,
  Settings as SettingsIcon,
  Smartphone,
  Square,
  Sun,
  Timer,
  UserSearch,
  Trash2,
  TriangleAlert,
  Undo2,
  Video,
  VideoOff,
  Volume2,
  X,
} from 'lucide-react';

export const PersonFalling = createLucideIcon('PersonFalling', [
  ['circle', { cx: '5.5', cy: '5.5', r: '2.5', key: 'head' }],
  ['path', { d: 'm8 10.5 4 5', key: 'body' }],
  ['path', { d: 'M8 10.5h5L16 7', key: 'arm' }],
  ['path', { d: 'm12 15.5 4.5-3.5 4 1.5', key: 'leg1' }],
  ['path', { d: 'm12 15.5 6 1.5', key: 'leg2' }],
  ['path', { d: 'M3 21h18', key: 'ground' }],
]);

export const PersonLying = createLucideIcon('PersonLying', [
  ['circle', { cx: '4.5', cy: '12.5', r: '2.5', key: 'head' }],
  ['path', { d: 'M9.5 15H15l3-5 3 5', key: 'body' }],
  ['path', { d: 'M2.5 20h19', key: 'ground' }],
]);

export const ALERT_ICONS: Record<AlertKind, LucideIcon> = {
  fall: PersonFalling,
  ground: PersonLying,
  entry: DoorOpen,
  stay: Timer,
  absence: UserSearch,
  offline: VideoOff,
  test: BellRing,
};

/** The logo: a zone with a point in it. */
export function Mark({ size, stroke = 2.3 }: { size: number; stroke?: number }) {
  return (
    <svg aria-hidden="true" width={size} height={size} viewBox="0 0 24 24" fill="none">
      <path
        d="M3.97 11.91Q3.0 6.6 8.26 5.38L13.64 4.12Q18.9 2.9 19.74 8.23L20.46 12.87Q21.3 18.2 15.98 19.12L10.92 19.98Q5.6 20.9 4.63 15.59Z"
        stroke="currentColor"
        strokeWidth={stroke}
        strokeLinejoin="round"
      />
      <circle cx="13.6" cy="13.6" r="2.9" fill="currentColor" />
    </svg>
  );
}
