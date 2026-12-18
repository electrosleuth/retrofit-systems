<script lang="ts">
    import { untrack } from 'svelte';
    import Dialog from '../ui/Dialog.svelte';
    import Alert from '../ui/Alert.svelte';
    import StepProgress from '../ui/StepProgress.svelte';
    import { app } from '../../lib/app-state.svelte';
    import { rs1, error_message } from '../../lib/bridge';

    let { open, onclose }: { open: boolean; onclose: () => void } = $props();

    const hosts = $derived(app.state?.device.supported_hosts ?? []);
    const current_id = $derived(app.state?.device.info?.hostId);

    let selected = $state(0);
    let running = $state(false);
    // Captured at Apply: the host list is empty while the device restarts.
    let target_name = $state('');
    let applied_name = $state<string | null>(null);
    let error = $state<string | null>(null);

    const stage = $derived(app.state?.host_change.stage ?? 'idle');
    const reconnecting = $derived(stage === 'rebooting' && app.state?.connection !== 'connected');

    // Reset each time the dialog opens. State snapshots arrive with every status poll, so read
    // them untracked; otherwise the user's selection is overwritten while the dialog is open.
    $effect(() => {
        if (open) {
            untrack(() => {
                const index = hosts.findIndex(([id]) => id === current_id);
                selected = Math.max(0, index);
                applied_name = null;
                error = null;
            });
        }
    });

    async function apply() {
        running = true;
        error = null;
        target_name = hosts[selected]?.[1] ?? '';
        try {
            await rs1.set_host(selected);
            applied_name = target_name;
        } catch (e) {
            error = error_message(e);
        } finally {
            running = false;
        }
    }
</script>

<Dialog {open} title="Change host" closable={!running} {onclose}>
    {#if running}
        <StepProgress label={stage === 'rebooting' ? `Restarting with ${target_name}` : `Setting host to ${target_name}`} />
        <p>
            {reconnecting
                ? 'The device is restarting to apply the new host and will reconnect automatically.'
                : 'Keep the device powered and nearby.'}
        </p>
    {:else if applied_name}
        <Alert kind="success">Host set to <b>{applied_name}</b>. The device restarted and is ready.</Alert>
    {:else}
        <p>Choose the radio (host) this RS-1 is installed in. The device restarts to apply the change.</p>
        <select class="field" bind:value={selected}>
            {#each hosts as [id, name], index (id)}
                <option value={index}>{name}{id === current_id ? ' (current)' : ''}</option>
            {/each}
        </select>
        {#if error}
            <Alert>{error}</Alert>
        {/if}
    {/if}

    {#snippet footer()}
        {#if applied_name}
            <button class="btn primary" onclick={onclose}>Done</button>
        {:else}
            <button class="btn" onclick={onclose} disabled={running}>Cancel</button>
            <button class="btn primary" onclick={apply} disabled={running || hosts[selected]?.[0] === current_id}>Apply</button>
        {/if}
    {/snippet}
</Dialog>

<style>
    p {
        margin: 0;
    }

    select {
        width: 100%;
    }
</style>
