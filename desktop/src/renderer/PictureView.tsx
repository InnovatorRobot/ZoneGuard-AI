import { type MouseEvent, useEffect, useRef } from 'react';
import { nearestLine, zoneProblem } from '../shared/geometry';
import { skeletonOf } from '../shared/pose';
import type { Person, Point, Zone, ZoneType } from '../shared/types';
import type { Draft } from './draft';
import { type Picture, useSize } from './hooks';
import { Bed, CircleSlash2, Eye, EyeOff, Timer, UserSearch } from './icons';

const ZONE_ICONS = {
  monitor: Eye,
  noEntry: CircleSlash2,
  timeLimit: Timer,
  absence: UserSearch,
  rest: Bed,
  ignore: EyeOff,
} satisfies Record<ZoneType, unknown>;
const DASHES: Record<ZoneType, string | undefined> = {
  monitor: undefined,
  noEntry: '16 7',
  timeLimit: '18 7 2 7',
  absence: '3 8',
  rest: '8 8',
  ignore: '.1 7',
};

/** Fits the picture into the space without cutting anything off. */
function fit(width: number, height: number, ratio: number) {
  return width / height > ratio
    ? { width: Math.round(height * ratio), height: Math.round(height) }
    : { width: Math.round(width), height: Math.round(width / ratio) };
}

function Outline(props: { path: string; color: string; width: number; dash?: string | undefined }) {
  const common = {
    d: props.path,
    fill: 'none',
    strokeLinejoin: 'round' as const,
    strokeLinecap: 'round' as const,
    strokeDasharray: props.dash,
  };
  return (
    <>
      <path {...common} stroke="#0D0F0C" strokeOpacity={0.42} strokeWidth={props.width + 2.2} />
      <path {...common} stroke={props.color} strokeWidth={props.width} />
    </>
  );
}

/** The body as lines between the joints. */
function Body(props: { person: Person; width: number; height: number; small: boolean }) {
  const { person, width, height, small } = props;
  const { bones, joints } = skeletonOf(person, width, height);
  // Thinner for somebody far away, so that the body stays visible.
  const size = Math.max(person.w * width, person.h * height);
  const line = Math.max(small ? 1.2 : 1.8, Math.min(4, size / 90));
  const place = ([x, y]: [number, number]) => `${x.toFixed(1)} ${y.toFixed(1)}`;
  return (
    <g className={`pose ${person.alarm ? 'alarm' : ''}`} strokeLinecap="round" fill="none">
      {[false, true].map((sure) => {
        const path = bones
          .filter((bone) => bone.sure === sure)
          .map(({ from, to }) => `M${place(from)}L${place(to)}`)
          .join('');
        return (
          <g key={String(sure)} className={sure ? '' : 'unsure'}>
            <path d={path} className="edge" strokeWidth={line + 2.4} />
            <path d={path} className="bone" strokeWidth={line} />
            {joints
              .filter((joint) => joint.sure === sure)
              .map(({ at: [x, y] }, index) => (
                <circle key={index} cx={x} cy={y} r={line * 1.25} className="joint" strokeWidth={line * 0.55} />
              ))}
          </g>
        );
      })}
    </g>
  );
}

export function PictureView(props: {
  picture: Picture;
  zones: Zone[];
  selected?: number | null;
  /** The live drawing on top: people, zones and names. */
  live: boolean;
  faded: boolean;
  small?: boolean;
  showPose: boolean;
  draft?: Draft | null;
  onDraft?: (points: Point[], done: boolean) => void;
}) {
  const { picture, draft, small, onDraft } = props;
  const { details, image } = picture;
  const [box, space] = useSize();
  const canvas = useRef<HTMLCanvasElement>(null);
  const dragged = useRef<number | null>(null);
  const moved = useRef(false);

  useEffect(() => {
    const element = canvas.current;
    if (!element) return;
    if (element.width !== image.width || element.height !== image.height) {
      element.width = image.width;
      element.height = image.height;
    }
    element.getContext('2d')?.drawImage(image, 0, 0);
  }, [image]);

  const ratio = details.width / details.height;
  const { width, height } = space.height > 0 ? fit(space.width, space.height, ratio) : space;
  const path = (points: Point[], open = false) =>
    points.length === 0
      ? ''
      : `M${points.map(([x, y]) => `${(x * width).toFixed(1)} ${(y * height).toFixed(1)}`).join('L')}${open ? '' : 'Z'}`;

  const alarmed = (zone: Zone) => details.alarmZones.includes(zone.id);
  const shown = props.live && !draft ? props.zones.filter((zone) => zone.enabled) : [];
  const selected = shown.find((zone) => zone.id === props.selected);

  const at = (event: { clientX: number; clientY: number }): Point => {
    const area = canvas.current!.getBoundingClientRect();
    const limit = (value: number) => Math.max(0, Math.min(1, value));
    return [
      limit((event.clientX - area.left) / area.width),
      limit((event.clientY - area.top) / area.height),
    ];
  };

  const onClick = (event: MouseEvent) => {
    if (!draft || !onDraft) return;
    const { points } = draft;
    const point = at(event);
    if (draft.id === 0 && points.length < 3) {
      onDraft([...points, point], true);
      return;
    }
    const line = nearestLine(points, point, width, height);
    if (line.distance < 12) {
      onDraft([...points.slice(0, line.index + 1), point, ...points.slice(line.index + 1)], true);
    } else if (draft.id === 0) {
      onDraft([...points, point], true);
    }
  };

  const problem = draft ? zoneProblem(draft.points) : '';
  const open = !!draft && draft.points.length < 3;
  const remove = (index: number) => {
    if (draft && draft.points.length > 3) {
      onDraft?.(draft.points.filter((_, other) => other !== index), true);
    }
  };

  return (
    <div className="picture-space" ref={box}>
      <div
        className={`picture ${draft ? 'editing' : ''}`}
        style={{ width, height }}
        onClick={onClick}
        data-testid="picture"
      >
        <canvas ref={canvas} className={props.faded ? 'faded' : ''} role="img" aria-label="Video" />
        <svg aria-hidden width={width} height={height}>
          {draft && (
            <path
              d={`M0 0H${width}V${height}H0Z${open ? '' : path(draft.points)}`}
              fill="#0D0F0C"
              fillOpacity={0.55}
              fillRule="evenodd"
            />
          )}
          {selected && <path d={path(selected.points)} fill="#BFE3C9" fillOpacity={0.2} />}
          {shown.map((zone) =>
            alarmed(zone) ? (
              <g key={zone.id}>
                <path d={path(zone.points)} fill="#FF5B50" fillOpacity={0.07} />
                <Outline path={path(zone.points)} color="#FF5B50" width={small ? 2 : 3} />
              </g>
            ) : (
              <Outline
                key={zone.id}
                path={path(zone.points)}
                color="#fff"
                width={small ? 1.4 : 2.4}
                dash={DASHES[zone.type]}
              />
            ),
          )}
          {props.live &&
            props.showPose &&
            !draft &&
            details.people.map((person) => (
              <Body key={person.id} person={person} width={width} height={height} small={!!small} />
            ))}
          {draft && draft.points.length > 0 && (
            <Outline
              path={path(draft.points, open)}
              color={problem ? '#FF6A5F' : '#fff'}
              width={2.8}
              dash={problem ? '9 8' : undefined}
            />
          )}
        </svg>
        {props.live &&
          !small &&
          !draft &&
          details.people.map((person) => (
            <div
              key={person.id}
              className={`person ${person.alarm ? 'alarm' : ''}`}
              style={{
                left: person.x * width,
                top: person.y * height,
                width: person.w * width,
                height: person.h * height,
              }}
            >
              <span className={person.y * height < 36 ? 'inside' : ''}>Person {person.id}</span>
            </div>
          ))}
        {!small &&
          shown.map((zone) => {
            const top = zone.points.reduce((best, point) => (point[1] < best[1] ? point : best));
            const Icon = ZONE_ICONS[zone.type];
            return (
              <div
                key={zone.id}
                className={`zone-name ${alarmed(zone) ? 'alarm' : ''}`}
                style={{
                  left: Math.max(8, Math.min(width - 150, top[0] * width)),
                  top: Math.max(8, top[1] * height - 34),
                }}
              >
                <Icon size={15} aria-hidden />
                <span>{zone.name}</span>
              </div>
            );
          })}
        {draft?.points.map(([x, y], index) => (
          <button
            // Points have no identity of their own, and none is needed here.
            key={index}
            type="button"
            className="handle"
            aria-label={`Point ${index + 1}, arrow keys move it, Delete removes it`}
            style={{ left: x * width, top: y * height }}
            onClick={(event) => event.stopPropagation()}
            onPointerDown={(event) => {
              if (event.button !== 0) return;
              event.currentTarget.setPointerCapture(event.pointerId);
              dragged.current = index;
              moved.current = false;
            }}
            onPointerMove={(event) => {
              if (dragged.current !== index) return;
              moved.current = true;
              const point = at(event);
              onDraft?.(draft.points.map((old, other) => (other === index ? point : old)), false);
            }}
            onPointerUp={() => {
              if (dragged.current === index && moved.current) onDraft?.(draft.points, true);
              dragged.current = null;
            }}
            onContextMenu={(event) => {
              event.preventDefault();
              remove(index);
            }}
            onKeyDown={(event) => {
              if (event.key === 'Delete' || event.key === 'Backspace') remove(index);
              const step = {
                ArrowLeft: [-0.005, 0],
                ArrowRight: [0.005, 0],
                ArrowUp: [0, -0.005],
                ArrowDown: [0, 0.005],
              }[event.key];
              if (!step) return;
              event.preventDefault();
              const limit = (value: number) => Math.max(0, Math.min(1, value));
              const point: Point = [limit(x + step[0]!), limit(y + step[1]!)];
              onDraft?.(draft.points.map((old, other) => (other === index ? point : old)), true);
            }}
          >
            <span />
          </button>
        ))}
      </div>
    </div>
  );
}
