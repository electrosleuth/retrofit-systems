<script lang="ts">
    import type { Component } from 'svelte';
    import HardDriveDownload from '@lucide/svelte/icons/hard-drive-download';
    import Car from '@lucide/svelte/icons/car';
    import Stethoscope from '@lucide/svelte/icons/stethoscope';
    import RotateCcw from '@lucide/svelte/icons/rotate-ccw';
    import Card from './ui/Card.svelte';
    import Tooltip from './ui/Tooltip.svelte';
    import FirmwareDialog from './utilities/FirmwareDialog.svelte';
    import HostDialog from './utilities/HostDialog.svelte';
    import DiagnosticsDialog from './utilities/DiagnosticsDialog.svelte';
    import ResetDialog from './utilities/ResetDialog.svelte';
    import { app } from '../lib/app-state.svelte';

    type Utility_Id = 'firmware' | 'host' | 'diagnostics' | 'reset';

    let open = $state<Utility_Id | null>(null);

    const ready = $derived(Boolean(app.state?.device.ready));
    const info = $derived(app.state?.device.info);
    const crash_count = $derived(Number(info?.crashTot ?? 0));

    const utilities = $derived<Array<{ id: Utility_Id; label: string; description: string; icon: Component; visible: boolean; badge?: number; tone?: string }>>([
        { id: 'firmware', label: 'Update', icon: HardDriveDownload, visible: true,
          description: 'Install new firmware from an .rsbin file to get new features and fixes.' },
        { id: 'host', label: 'Host', icon: Car, visible: Boolean(info?.ricFwVer),
          description: 'Set or change the radio (host) this RS-1 is installed in.' },
        { id: 'diagnostics', label: 'Diagnostics', icon: Stethoscope, visible: true, badge: crash_count,
          description: 'Collect status, logs, and crash reports into a ZIP for support.' },
        { id: 'reset', label: 'Reset', icon: RotateCcw, visible: true, tone: 'danger',
          description: 'Erase pairings and return all settings to factory values.' },
    ]);
</script>

<Card title="Utilities">
    <div class="grid">
        {#each utilities.filter(u => u.visible) as utility (utility.id)}
            <Tooltip text={utility.description} align="start">
                <button class="utility {utility.tone ?? ''}" disabled={!ready} onclick={() => (open = utility.id)}>
                    <utility.icon size={16} />
                    <span>{utility.label}</span>
                    {#if utility.badge}<span class="badge" title="{utility.badge} stored crash reports">{utility.badge}</span>{/if}
                </button>
            </Tooltip>
        {/each}
    </div>
</Card>

<FirmwareDialog open={open === 'firmware'} onclose={() => (open = null)} />
<HostDialog open={open === 'host'} onclose={() => (open = null)} />
<DiagnosticsDialog open={open === 'diagnostics'} onclose={() => (open = null)} />
<ResetDialog open={open === 'reset'} onclose={() => (open = null)} />

<style>
    .grid {
        display: grid;
        grid-template-columns: repeat(2, 1fr);
        gap: 8px;
    }

    .grid :global(> span) {
        display: flex;
    }

    /* Beveled push button */
    .utility {
        position: relative;
        display: flex;
        flex: 1;
        align-items: center;
        gap: 7px;
        height: 40px;
        padding: 0 10px;
        border: 1px solid var(--panel-edge);
        border-radius: var(--radius-sm);
        background: linear-gradient(180deg, var(--button-top), var(--button-bottom));
        box-shadow:
            inset 0 1px 0 rgb(255 255 255 / 0.09),
            0 2px 3px rgb(0 0 0 / 0.45);
        color: var(--text-secondary);
        font-family: var(--font-label);
        font-size: 13px;
        font-weight: 600;
        letter-spacing: 0.08em;
        text-transform: uppercase;
        cursor: pointer;
    }

    .utility:hover:not(:disabled) {
        color: var(--text);
        filter: brightness(1.12);
    }

    .utility:active:not(:disabled) {
        transform: translateY(1px);
        box-shadow: inset 0 2px 4px rgb(0 0 0 / 0.6);
    }

    .utility:disabled {
        opacity: 0.4;
        cursor: not-allowed;
    }

    .utility.danger:hover:not(:disabled) {
        color: var(--led-red);
    }

    .badge {
        position: absolute;
        top: -7px;
        right: -6px;
        min-width: 20px;
        height: 18px;
        padding: 0 5px;
        border: 1px solid var(--glass-edge);
        border-radius: 3px;
        background: var(--glass);
        color: var(--accent);
        font-family: var(--font-seg7);
        font-size: 10px;
        line-height: 16px;
        text-align: center;
        text-shadow: 0 0 5px var(--accent);
    }
</style>
