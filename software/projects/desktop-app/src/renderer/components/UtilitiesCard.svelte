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
        { id: 'host', label: 'Host', icon: Car, visible: Boolean(info?.rcuFwVer),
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
                    <utility.icon size={18} />
                    <span>{utility.label}</span>
                    {#if utility.badge}<span class="badge num" title="{utility.badge} stored crash reports">{utility.badge}</span>{/if}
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

    .utility {
        position: relative;
        display: flex;
        flex: 1;
        align-items: center;
        gap: 8px;
        height: 38px;
        padding: 0 10px;
        border: 1px solid var(--border);
        border-radius: var(--radius-sm);
        background: var(--surface-raised);
        color: var(--text-secondary);
        font-weight: 600;
        cursor: pointer;
        transition: border-color 120ms, color 120ms, background 120ms;
    }

    .utility:hover:not(:disabled) {
        border-color: var(--brand-secondary);
        background: var(--surface-hover);
        color: var(--text);
    }

    .utility.danger:hover:not(:disabled) {
        border-color: var(--danger);
    }

    .utility:disabled {
        opacity: 0.4;
        cursor: not-allowed;
    }

    .badge {
        position: absolute;
        top: -6px;
        right: -6px;
        min-width: 18px;
        height: 18px;
        padding: 0 5px;
        border-radius: 9px;
        background: var(--accent-orange);
        color: #1a1208;
        font-size: 11px;
        font-weight: 700;
        line-height: 18px;
    }
</style>
