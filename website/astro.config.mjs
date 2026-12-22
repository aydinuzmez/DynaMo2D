import { defineConfig } from 'astro/config';
const base = '/DynaMo2D';
export default defineConfig({
  site: 'https://aydinuzmez.github.io',
  base,
  trailingSlash: 'always',
  redirects: {
    '/features': base + '/#features',
    '/changelog': base + '/download/#changelog',
    '/community': base + '/docs/#community',
  },
});
