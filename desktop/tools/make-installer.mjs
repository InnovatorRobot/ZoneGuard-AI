// Builds the .deb package in dist/. Needs the engine, built in ../build (or in
// the folder given as the first argument). The package depends on the libraries
// of the Ubuntu version it is built on.
import { execFileSync } from 'node:child_process';
import { copyFileSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';

const root = resolve(import.meta.dirname, '..');
const build = resolve(process.argv[2] ?? join(root, '../build'));
const dist = join(root, 'dist');
const engine = join(dist, 'engine');
const run = (program, ...args) => execFileSync(program, args, { cwd: root, stdio: 'inherit' });

rmSync(dist, { recursive: true, force: true });
run('cmake', '--install', build, '--component', 'engine', '--strip', '--prefix', engine);

// The Ubuntu packages with the libraries that both programs load.
const folder = mkdtempSync(join(tmpdir(), 'zoneguard-deb-'));
try {
  mkdirSync(join(folder, 'debian'));
  writeFileSync(join(folder, 'debian/control'), 'Source: zoneguard\n\nPackage: zoneguard\nArchitecture: any\n');
  const output = execFileSync(
    'dpkg-shlibdeps',
    [
      '-O',
      '--ignore-missing-info', // for the libraries inside the package
      `-l${engine}`,
      `-l${join(root, 'node_modules/electron/dist')}`,
      join(engine, 'zoneguard-engine'),
      join(root, 'node_modules/electron/dist/electron'),
    ],
    { cwd: folder, encoding: 'utf8', stdio: ['ignore', 'pipe', 'inherit'] },
  );
  const found = output.trim().replace('shlibs:Depends=', '').split(', ');
  // Loaded by Electron while it runs, so they cannot be found above.
  const depends = [...found, 'libnotify4', 'xdg-utils'];
  writeFileSync(join(dist, 'depends.json'), JSON.stringify(depends));
} finally {
  rmSync(folder, { recursive: true });
}

const icons = join(dist, 'icons');
mkdirSync(icons);
copyFileSync(join(root, 'resources/icon.png'), join(icons, '512x512.png'));

// Licences of what the build copies into the interface.
const packages = ['react', 'react-dom', 'scheduler', 'lucide-react', '@fontsource-variable/figtree'];
const licences = packages.map((name) => {
  const path = join(root, 'node_modules', name);
  const file = readdirSync(path).find((entry) => /^licen[cs]e/i.test(entry));
  if (!file) throw new Error(`No licence found for ${name}`);
  return `${name}\n${'='.repeat(name.length)}\n\n${readFileSync(join(path, file), 'utf8').trim()}\n`;
});
writeFileSync(join(dist, 'THIRD-PARTY.txt'), licences.join('\n\n'));

const bin = join(root, 'node_modules/.bin');
run(join(bin, 'electron-vite'), 'build');
run(join(bin, 'electron-builder'), '--linux', 'deb', '--publish', 'never', '--config', 'electron-builder.config.mjs');
