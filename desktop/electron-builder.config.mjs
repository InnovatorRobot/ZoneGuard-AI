// The Linux installer. Use `npm run dist`, which prepares what this file needs.
import { readFileSync, rmSync } from 'node:fs';
import { join } from 'node:path';

/** @type {import('electron-builder').Configuration} */
export default {
  appId: 'com.innovatorrobot.zoneguard',
  productName: 'ZoneGuard',
  electronDist: 'node_modules/electron/dist',
  publish: null, // there are no automatic updates
  directories: { output: 'dist' },
  files: ['out/**', 'resources/**', 'package.json'],
  extraResources: [
    { from: 'dist/engine', to: 'engine' },
    { from: 'dist/THIRD-PARTY.txt', to: 'THIRD-PARTY.txt' },
    { from: '../LICENSE', to: 'LICENSE' },
    { from: '../THIRD_PARTY.md', to: 'THIRD-PARTY-OVERVIEW.md' },
  ],
  afterPack: ({ appOutDir }) => rmSync(join(appOutDir, 'resources/default_app.asar')),
  linux: {
    target: 'deb',
    executableName: 'zoneguard',
    syncDesktopName: true, // links the window to its icon in the dock
    icon: 'dist/icons',
    category: 'Utility',
    synopsis: 'Fall detection with monitoring zones',
    description: 'Watches a camera or video and raises an alarm when somebody falls.',
    // An address that GitHub already shows on every commit.
    maintainer: 'InnovatorRobot <31277533+InnovatorRobot@users.noreply.github.com>',
  },
  deb: {
    packageName: 'zoneguard',
    artifactName: 'zoneguard_${version}_ubuntu24.04_${arch}.deb',
    depends: JSON.parse(readFileSync('dist/depends.json', 'utf8')),
  },
};
