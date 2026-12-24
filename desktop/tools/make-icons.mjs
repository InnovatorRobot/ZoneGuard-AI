// Draws the app and tray icons in resources/. Run it again after changing the logo:
//   node tools/make-icons.mjs [path of a Chrome or Chromium program]
import { chromium } from 'playwright-core';

const MARK =
  'M3.97 11.91Q3.0 6.6 8.26 5.38L13.64 4.12Q18.9 2.9 19.74 8.23L20.46 12.87Q21.3 18.2 15.98 19.12L10.92 19.98Q5.6 20.9 4.63 15.59Z';
const DOT = (color) => `<circle cx="13.6" cy="13.6" r="2.9" fill="${color}"/>`;
const SLASH = (color) =>
  `<path d="M7 18 17.5 6" stroke="${color}" stroke-width="2.3" stroke-linecap="round"/>`;

// Every state has its own shape too, for people who see colours differently.
const icons = {
  'tray-stopped': ['#5A5F58', '#FFFFFF', ''],
  'tray-monitoring': ['#A9CDB3', '#14221A', DOT('#14221A')],
  'tray-lost': ['#F2B84B', '#2B1D00', SLASH('#2B1D00')],
  'tray-alarm': ['#C8372D', '#FFFFFF', DOT('#FFFFFF')],
  icon: ['#2A3A2F', '#A9CDB3', DOT('#A9CDB3')],
};

const browser = await chromium.launch(
  process.argv[2] ? { executablePath: process.argv[2] } : { channel: 'chrome' },
);
const page = await browser.newPage();
for (const [name, [background, color, extra]] of Object.entries(icons)) {
  const sizes = name === 'icon' ? { icon: 512 } : { [name]: 24, [`${name}@2x`]: 48 };
  for (const [file, size] of Object.entries(sizes)) {
    await page.setViewportSize({ width: size, height: size });
    await page.setContent(
      `<style>body{margin:0}svg{display:block}</style>
       <svg width="${size}" height="${size}" viewBox="-3 -3 30 30" fill="none">
         <rect x="-3" y="-3" width="30" height="30" rx="10" fill="${background}"/>
         <path d="${MARK}" stroke="${color}" stroke-width="2.3" stroke-linejoin="round"/>${extra}
       </svg>`,
    );
    await page.screenshot({ path: `resources/${file}.png`, omitBackground: true });
  }
}
await browser.close();
