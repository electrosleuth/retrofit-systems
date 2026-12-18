<script lang="ts">
    import { untrack } from 'svelte';
    import Dialog from '../ui/Dialog.svelte';
    import StepProgress from '../ui/StepProgress.svelte';
    import Alert from '../ui/Alert.svelte';
    import { app } from '../../lib/app-state.svelte';
    import { rs1, error_message } from '../../lib/bridge';
    import type { Firmware_Section } from '../../../shared/types';

    let { open, onclose }: { open: boolean; onclose: () => void } = $props();

    const RCU_STEPS: Partial<Record<Firmware_Section['rcu_stage'], [string, boolean]>> = {
        preparing: ['Preparing controller (RCU) update', false],
        download: ['Sending controller firmware', true],
        installStart: ['Starting controller bootloader', false],
        bootloader: ['Starting controller bootloader', false],
        installWriting: ['Writing controller firmware', true],
        finalizing: ['Verifying controller firmware', false],
        done: ['Controller firmware installed', false],
    };
    const BTM_STEPS: Partial<Record<Firmware_Section['stage'], [string, boolean]>> = {
        preparing: ['Preparing Bluetooth module update', false],
        updating: ['Sending Bluetooth module firmware', true],
        rebooting: ['Restarting device', false],
    };

    let running = $state(false);
    let error = $state<string | null>(null);
    // Show a finished result only for an update started since the dialog opened.
    let started_here = $state(false);

    const fw = $derived(app.state?.firmware);
    const info = $derived(app.state?.device.info);
    const complete = $derived(fw?.stage === 'complete');
    const step = $derived.by(() => {
        if (!fw) return null;
        const entry = fw.stage !== 'idle' ? BTM_STEPS[fw.stage] : RCU_STEPS[fw.rcu_stage];
        return entry ? { label: entry[0], progress: entry[1] ? fw.progress : null } : null;
    });
    const waiting_for_reconnect = $derived(fw?.stage === 'rebooting' && app.state?.connection !== 'connected');
    const show_complete = $derived(complete && started_here && !running);
    const in_progress = $derived(Boolean(step) && !complete);

    // Start fresh each time the dialog opens; track only `open`.
    $effect(() => {
        if (open && !untrack(() => running)) {
            untrack(() => {
                started_here = false;
                error = null;
            });
        }
    });

    async function start() {
        running = true;
        started_here = true;
        error = null;
        try {
            await rs1.install_firmware();
        } catch (e) {
            error = error_message(e);
        } finally {
            running = false;
        }
    }
</script>

<Dialog {open} title="Update firmware" closable={!running} {onclose}>
    {#if error}
        <Alert>Update failed: {error}</Alert>
    {/if}

    {#if show_complete}
        <Alert kind="success">
            Update complete. Bluetooth module <b>{info?.fwversion ?? '—'}</b>{#if info?.rcuFwVer}, controller <b>{info.rcuFwVer}</b>{/if}.
        </Alert>
    {:else if step && in_progress && !error}
        <StepProgress label={step.label} progress={step.progress} />
        {#if waiting_for_reconnect}
            <p>The device is installing the update and will reconnect automatically.</p>
        {:else}
            <p>Keep the device powered and nearby until the update finishes.</p>
        {/if}
    {:else}
        <p>Choose an <code>.rsbin</code> firmware package. The controller (RCU) and Bluetooth module are updated in turn; the device restarts at the end.</p>
    {/if}

    {#snippet footer()}
        {#if show_complete}
            <button class="btn primary" onclick={onclose}>Done</button>
        {:else}
            <button class="btn" onclick={onclose} disabled={running}>Close</button>
            {#if !running && !in_progress}
                <button class="btn primary" onclick={start} disabled={!app.state?.device.ready}>Choose file…</button>
            {/if}
        {/if}
    {/snippet}
</Dialog>

<style>
    p {
        margin: 0;
    }

    code {
        color: var(--brand-secondary);
    }
</style>
