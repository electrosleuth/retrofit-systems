import THEMES from '../../shared/themes.json';
import { rs1, error_message } from './bridge';
import { toasts } from './toasts.svelte';

export interface Theme_Info {
    id: string;
    name: string;
}

export const THEME_LIST: Theme_Info[] = THEMES;

class Theme_Store {
    current = $state(THEME_LIST[0].id);
}

export const theme = new Theme_Store();

function apply(id: string) {
    document.documentElement.dataset.theme = id;
    theme.current = id;
}

/** Apply the saved theme; call before mounting so the first paint uses it. */
export async function load_theme() {
    try {
        apply((await rs1.get_preferences()).theme);
    } catch (error) {
        console.error('Failed to load preferences:', error);
        apply(THEME_LIST[0].id);
    }
}

export async function set_theme(id: string) {
    const previous = theme.current;
    apply(id);
    try {
        await rs1.set_preferences({ theme: id });
    } catch (error) {
        apply(previous);
        toasts.show(`Couldn't save theme: ${error_message(error)}`);
    }
}
