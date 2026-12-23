import type { Factory_Bridge } from '../../shared/types';

export const factory: Factory_Bridge = window.factory;

export function error_message(error: unknown): string {
    const message = error instanceof Error ? error.message : String(error);
    return message
        .replace(/^Error invoking remote method '[^']+': /, '')
        .replace(/^\w*Error: /, '');
}
