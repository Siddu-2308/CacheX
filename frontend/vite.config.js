import { defineConfig } from 'vite';
import { fileURLToPath } from 'node:url';
import tailwind from '@tailwindcss/vite';
const chart = process.env.CACHEX_OFFLINE_CHART
  ? 'OfflineChart'
  : 'LatencyChart';
export default defineConfig({
  base: './',
  resolve: {
    alias: {
      '@latency-chart': fileURLToPath(
        new URL('./src/' + chart + '.tsx', import.meta.url),
      ),
    },
  },
  plugins: [tailwind()],
  server: { proxy: { '/api': 'http://127.0.0.1:6380' } },
});
