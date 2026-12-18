// `npm run dev`: start the Vite dev server (hot reload for the renderer) and launch Electron
// pointed at it. Main-process changes still need a restart.
import { spawn } from 'node:child_process';
import { createServer } from 'vite';
import electron_path from 'electron';

const server = await createServer({ configFile: 'vite.config.mjs' });
await server.listen();
const url = server.resolvedUrls.local[0];
console.log(`Renderer dev server at ${url}`);

const app = spawn(electron_path, ['.'], {
    stdio: 'inherit',
    env: { ...process.env, RS_RENDERER_DEV_URL: url },
});
app.on('exit', async code => {
    await server.close();
    process.exit(code ?? 0);
});
