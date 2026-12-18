import { defineConfig } from 'vite';
import { svelte } from '@sveltejs/vite-plugin-svelte';

// Renderer build. Output is loaded by the main process with loadFile(), so asset URLs must be
// relative (base './').
export default defineConfig({
    root: 'src/renderer',
    base: './',
    plugins: [svelte()],
    build: {
        outDir: '../../build/renderer',
        emptyOutDir: true,
    },
    server: {
        port: 5173,
        strictPort: true,
    },
});
