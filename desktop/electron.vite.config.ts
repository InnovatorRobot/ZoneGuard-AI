import react from '@vitejs/plugin-react';
import { defineConfig } from 'electron-vite';

/** The finished app may only use its own files. Development needs more. */
const contentSecurityPolicy = {
  name: 'content-security-policy',
  apply: 'build' as const,
  transformIndexHtml: () => [
    {
      tag: 'meta',
      attrs: {
        'http-equiv': 'Content-Security-Policy',
        content:
          "default-src 'none'; script-src 'self'; style-src 'self'; font-src 'self'; media-src 'self'",
      },
      injectTo: 'head-prepend' as const,
    },
  ],
};

export default defineConfig({
  main: {},
  // A sandboxed window can only load a CommonJS preload script.
  preload: { build: { rollupOptions: { output: { format: 'cjs', entryFileNames: '[name].cjs' } } } },
  renderer: {
    plugins: [react(), contentSecurityPolicy],
    build: { assetsInlineLimit: 0 },
    server: { fs: { allow: ['..'] } }, // the alarm sound is shared with the Qt app
  },
});
