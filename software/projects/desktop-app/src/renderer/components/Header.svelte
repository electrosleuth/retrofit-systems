<script lang="ts">
    import AudioLines from '@lucide/svelte/icons/audio-lines';
    import Palette from '@lucide/svelte/icons/palette';
    import { THEME_LIST, theme, set_theme } from '../lib/theme.svelte';
    import type { Connection_State } from '../../shared/types';
    import { app } from '../lib/app-state.svelte';

    const CONNECTION = {
        'adapter-off': { text: 'Bluetooth off', tone: 'red' },
        scanning: { text: 'Searching for RS-1', tone: 'warn' },
        connecting: { text: 'Connecting', tone: 'warn' },
        initializing: { text: 'Loading device', tone: 'warn' },
        connected: { text: 'Connected', tone: 'green' },
    } as const satisfies Record<Connection_State, { text: string; tone: string }>;

    const state = $derived(app.state?.connection ?? 'adapter-off');
    const connection = $derived(CONNECTION[state]);
    const model = $derived(app.state?.device.info?.model);
</script>

<header>
    <div class="brand">
        <!-- Placeholder until there is an Electrosleuth logo. -->
        <div class="logo" aria-hidden="true"><AudioLines size={17} /></div>
        <span class="wordmark">ELECTROSLEUTH</span>
        <span class="badge label">{model ?? 'RS-1'} Dashboard</span>
    </div>

    <div class="right">
    <label class="theme" title="Display theme">
        <Palette size={14} />
        <select aria-label="Display theme" value={theme.current} onchange={event => set_theme(event.currentTarget.value)}>
            {#each THEME_LIST as option (option.id)}
                <option value={option.id}>{option.name}</option>
            {/each}
        </select>
    </label>
    <div class="status" role="status">
        <span class="led {connection.tone}" class:blink={state !== 'connected' && state !== 'adapter-off'}></span>
        <span>{connection.text}</span>
    </div>
    </div>
</header>

<style>
    header {
        position: relative;
        display: flex;
        align-items: center;
        justify-content: space-between;
        height: 54px;
        padding: 0 16px;
        border-bottom: 1px solid var(--panel-edge);
        background:
            var(--panel-texture),
            linear-gradient(180deg, var(--panel-top), var(--panel-bottom));
        box-shadow: 0 2px 8px rgb(0 0 0 / 0.4);
    }

    /* Chrome trim strip along the bottom edge */
    header::after {
        content: '';
        position: absolute;
        right: 0;
        bottom: -1px;
        left: 0;
        height: 1px;
        background: linear-gradient(90deg, transparent, rgb(255 255 255 / 0.18) 30%, rgb(255 255 255 / 0.18) 70%, transparent);
    }

    .brand {
        display: flex;
        align-items: center;
        gap: 12px;
    }

    .logo {
        display: grid;
        place-items: center;
        width: 30px;
        height: 30px;
        border-radius: 6px;
        background: linear-gradient(135deg, var(--brand-primary), var(--brand-secondary));
        box-shadow: inset 0 1px 0 rgb(255 255 255 / 0.3), 0 1px 3px rgb(0 0 0 / 0.5);
        color: #04140c;
    }

    .wordmark {
        font-size: 19px;
        font-weight: 700;
        letter-spacing: 0.14em;
        text-shadow: 0 1px 0 rgb(0 0 0 / 0.6);
    }

    .badge {
        padding: 3px 8px;
        border: 1px solid var(--border-strong);
        border-radius: 3px;
        color: var(--text-secondary);
    }

    .right {
        display: flex;
        align-items: center;
        gap: 10px;
    }

    .theme {
        display: flex;
        align-items: center;
        gap: 6px;
        height: 30px;
        padding: 0 4px 0 10px;
        border: 1px solid var(--panel-edge);
        border-radius: 5px;
        background: linear-gradient(180deg, var(--button-top), var(--button-bottom));
        box-shadow: inset 0 1px 0 var(--panel-highlight), 0 1px 2px rgb(0 0 0 / 0.4);
        color: var(--text-muted);
        cursor: pointer;
    }

    .theme:hover {
        color: var(--text-secondary);
    }

    .theme select {
        height: 100%;
        padding: 0 4px;
        border: 0;
        background: transparent;
        color: var(--text-secondary);
        font-family: var(--font-label);
        font-size: 12px;
        font-weight: 600;
        letter-spacing: 0.08em;
        text-transform: uppercase;
        outline: none;
        cursor: pointer;
    }

    .theme select option {
        background: var(--surface-raised);
        color: var(--text);
        text-transform: none;
    }

    /* Recessed status window with an indicator LED */
    .status {
        display: flex;
        align-items: center;
        gap: 9px;
        height: 30px;
        padding: 0 12px;
        border: 1px solid var(--glass-edge);
        border-radius: 5px;
        background: var(--glass);
        box-shadow: inset 0 2px 5px rgb(0 0 0 / 0.75), 0 1px 0 rgb(255 255 255 / 0.05);
        color: var(--status-text);
        font-family: var(--font-display-label);
        font-size: 12px;
        font-weight: 600;
        letter-spacing: 0.1em;
        text-transform: uppercase;
    }

    .led {
        --tone: var(--text-muted);
        width: 8px;
        height: 8px;
        border-radius: 50%;
        background: var(--tone);
        box-shadow: 0 0 8px var(--tone), inset 0 -1px 2px rgb(0 0 0 / 0.4);
    }

    .led.green { --tone: var(--led-green); }
    .led.warn { --tone: var(--warn); }
    .led.red { --tone: var(--led-red); }

    .blink {
        animation: blink 1s steps(2, start) infinite;
    }

    @keyframes blink {
        to { opacity: 0.2; }
    }
</style>
