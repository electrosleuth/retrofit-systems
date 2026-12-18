import type { Rs1_Bridge } from '../../shared/types';

declare global {
    interface Window {
        rs1: Rs1_Bridge;
    }
}

/** Main-process API exposed by src/preload.js. */
export const rs1: Rs1_Bridge = window.rs1;

/** Strip Electron's "Error invoking remote method 'x': Error: " wrapper from IPC errors. */
export function error_message(error: unknown): string {
    const message = error instanceof Error ? error.message : String(error);
    return message
        .replace(/^Error invoking remote method '[^']+': /, '')
        .replace(/^\w*Error: /, '');
}
