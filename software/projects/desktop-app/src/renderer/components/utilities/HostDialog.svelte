<script lang="ts">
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
    let applied_name = $state<string | null>(null);
    let error = $state<string | null>(null);

    // Reset each time the dialog opens.
    $effect(() => {
        if (open) {
            const index = hosts.findIndex(([id]) => id === current_id);
            selected = Math.max(0, index);
            applied_name = null;
            error = null;
        }
    });

    async function apply() {
        running = true;
        error = null;
        try {
            await rs1.set_host(selected);
            applied_name = hosts[selected]?.[1] ?? null;
        } catch (e) {
            error = error_message(e);
        } finally {
            running = false;
        }
    }
</script>

<Dialog {open} title="Change host" closable={!running} {onclose}>
    <p>Choose the radio (host) this RS-1 is installed in.</p>
    <select class="field" bind:value={selected} disabled={running || applied_name !== null}>
        {#each hosts as [id, name], index (id)}
            <option value={index}>{name}{id === current_id ? ' (current)' : ''}</option>
        {/each}
    </select>
    {#if running}
        <StepProgress label="Updating host" />
    {:else if applied_name}
        <Alert kind="success">Host set to <b>{applied_name}</b>. Power-cycle the host to finish.</Alert>
    {:else if error}
        <Alert>{error}</Alert>
    {/if}

    {#snippet footer()}
        <button class="btn" onclick={onclose} disabled={running}>{applied_name ? 'Done' : 'Cancel'}</button>
        {#if !applied_name}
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
