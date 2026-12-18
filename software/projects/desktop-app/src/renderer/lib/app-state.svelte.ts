import type { App_State } from '../../shared/types';
import { rs1 } from './bridge';

/**
 * Latest state snapshot from the main process. Snapshots are immutable and replaced wholesale,
 * so they are stored raw (not deeply proxied).
 */
class App_Store {
    state = $state.raw<App_State | null>(null);
}

export const app = new App_Store();

let started = false;

export function start_state_sync() {
    if (started) {
        return;
    }
    started = true;
    rs1.on_state_changed(state => {
        app.state = state;
    });
    // A change event that arrives before this reply is newer, so keep it.
    rs1.get_state().then(state => {
        app.state ??= state;
    });
}
