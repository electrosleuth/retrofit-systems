import type { Factory_Bridge } from '../shared/types';

declare global {
    interface Window {
        factory: Factory_Bridge;
    }
}

export {};
