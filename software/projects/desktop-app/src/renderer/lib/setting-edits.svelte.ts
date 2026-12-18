import { app } from './app-state.svelte';
import { rs1, error_message, is_disconnect_error } from './bridge';
import { toasts } from './toasts.svelte';

// The main process coalesces and throttles setting writes, so controls send on every change.
// While the user is adjusting a control, show their value rather than the device's last
// acknowledged one, so late acknowledgements don't make the control jump back.
const SETTLE_MS = 600;
const MAX_OVERRIDE_MS = 3000;

interface Override {
    value: boolean | number;
    edited_at: number;
}

class Setting_Edits {
    overrides = $state<Record<string, Override>>({});

    value(key: string): boolean | number | undefined {
        const override = this.overrides[key];
        if (override) {
            return override.value;
        }
        return app.state?.device.settings?.[key]?.value;
    }

    set(key: string, value: boolean | number) {
        const edited_at = performance.now();
        this.overrides[key] = { value, edited_at };
        rs1.set_setting(key, value).catch(error => {
            if (this.overrides[key]?.edited_at === edited_at) {
                delete this.overrides[key];
            }
            // The connection indicator already shows a dropped link; no toast needed.
            if (is_disconnect_error(error)) {
                return;
            }
            toasts.show(`Couldn't change ${app.state?.device.settings?.[key]?.name ?? key}: ${error_message(error)}`);
        });
        this.schedule_release(key, edited_at);
    }

    /** Drop the override once the device reports the value, or after a timeout. */
    private schedule_release(key: string, edited_at: number) {
        setTimeout(() => {
            const override = this.overrides[key];
            if (!override || override.edited_at !== edited_at) {
                return;
            }
            const remote = app.state?.device.settings?.[key]?.value;
            if (remote === override.value || performance.now() - edited_at > MAX_OVERRIDE_MS) {
                delete this.overrides[key];
            } else {
                this.schedule_release(key, edited_at);
            }
        }, SETTLE_MS);
    }
}

export const setting_edits = new Setting_Edits();
