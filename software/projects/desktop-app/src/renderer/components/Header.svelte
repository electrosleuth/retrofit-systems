<script lang="ts">
    import AudioLines from '@lucide/svelte/icons/audio-lines';
    import Bluetooth from '@lucide/svelte/icons/bluetooth';
    import BluetoothOff from '@lucide/svelte/icons/bluetooth-off';
    import BluetoothSearching from '@lucide/svelte/icons/bluetooth-searching';
    import BluetoothConnected from '@lucide/svelte/icons/bluetooth-connected';
    import type { Connection_State } from '../../shared/types';
    import { app } from '../lib/app-state.svelte';

    const CONNECTION = {
        'adapter-off': { text: 'Bluetooth off', tone: 'danger', icon: BluetoothOff },
        scanning: { text: 'Searching for RS-1', tone: 'searching', icon: BluetoothSearching },
        connecting: { text: 'Connecting', tone: 'busy', icon: Bluetooth },
        initializing: { text: 'Loading device', tone: 'busy', icon: Bluetooth },
        connected: { text: 'Connected', tone: 'ok', icon: BluetoothConnected },
    } satisfies Record<Connection_State, { text: string; tone: string; icon: unknown }>;

    const connection = $derived(CONNECTION[app.state?.connection ?? 'adapter-off']);
    const model = $derived(app.state?.device.info?.model);
</script>

<header>
    <div class="brand">
        <!-- Placeholder until there is an Electrosleuth logo. -->
        <div class="logo" aria-hidden="true"><AudioLines size={18} /></div>
        <span class="wordmark">ELECTROSLEUTH</span>
        <span class="divider"></span>
        <span class="product">{model ?? 'RS-1'} Dashboard</span>
    </div>

    <div class="pill {connection.tone}" role="status">
        <span class="dot"></span>
        <connection.icon size={14} />
        <span>{connection.text}</span>
    </div>
</header>

<style>
    header {
        display: flex;
        align-items: center;
        justify-content: space-between;
        height: 52px;
        padding: 0 16px;
        border-bottom: 1px solid var(--border);
        background: var(--surface);
    }

    .brand {
        display: flex;
        align-items: center;
        gap: 10px;
    }

    .logo {
        display: grid;
        place-items: center;
        width: 30px;
        height: 30px;
        border-radius: 8px;
        background: linear-gradient(135deg, var(--brand-primary), var(--brand-secondary));
        color: #0b1a12;
    }

    .wordmark {
        font-size: 18px;
        font-weight: 700;
        letter-spacing: 0.12em;
    }

    .divider {
        width: 1px;
        height: 18px;
        background: var(--border-strong);
    }

    .product {
        color: var(--text-muted);
        font-weight: 500;
    }

    .pill {
        --tone: var(--text-muted);
        display: flex;
        align-items: center;
        gap: 7px;
        height: 28px;
        padding: 0 12px;
        border: 1px solid color-mix(in srgb, var(--tone) 40%, transparent);
        border-radius: 14px;
        background: color-mix(in srgb, var(--tone) 10%, transparent);
        color: var(--tone);
        font-size: 13px;
        font-weight: 600;
    }

    .pill.ok { --tone: var(--ok); }
    .pill.busy { --tone: var(--warn); }
    .pill.searching { --tone: var(--accent-blue); }
    .pill.danger { --tone: var(--danger); }

    .dot {
        width: 7px;
        height: 7px;
        border-radius: 50%;
        background: var(--tone);
        box-shadow: 0 0 8px var(--tone);
    }

    .searching .dot,
    .busy .dot {
        animation: pulse 1.2s ease-in-out infinite;
    }

    @keyframes pulse {
        50% { opacity: 0.25; }
    }
</style>
