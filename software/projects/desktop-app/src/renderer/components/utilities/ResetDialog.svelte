<script lang="ts">
    import { untrack } from 'svelte';
    import Dialog from '../ui/Dialog.svelte';
    import Alert from '../ui/Alert.svelte';
    import StepProgress from '../ui/StepProgress.svelte';
    import { app } from '../../lib/app-state.svelte';
    import { rs1, error_message } from '../../lib/bridge';

    let { open, onclose }: { open: boolean; onclose: () => void } = $props();

    let running = $state(false);
    let requested = $state(false);
    let error = $state<string | null>(null);

    const stage = $derived(app.state?.factory_reset.stage ?? 'idle');

    // Reset when the dialog opens. Track only `open`; reacting to `running` would wipe the
    // result as soon as the reset finishes.
    $effect(() => {
        if (open && !untrack(() => running)) {
            untrack(() => {
                requested = false;
                error = null;
            });
        }
    });

    async function reset() {
        running = true;
        requested = true;
        error = null;
        try {
            await rs1.factory_reset();
        } catch (e) {
            error = error_message(e);
            requested = false;
        } finally {
            running = false;
        }
    }
</script>

<Dialog {open} title="Factory reset" closable={!running} {onclose}>
    {#if error}
        <Alert>{error}</Alert>
    {/if}
    {#if !requested}
        <Alert kind="warning">
            This erases all Bluetooth pairings and returns every setting to its factory value. It can't be undone.
        </Alert>
    {:else if running || stage !== 'idle'}
        <StepProgress label={stage === 'rebooting' ? 'Restarting device' : 'Resetting'} />
    {:else}
        <Alert kind="success">Reset complete. The device is restarting and will reconnect automatically.</Alert>
    {/if}

    {#snippet footer()}
        <button class="btn" onclick={onclose} disabled={running}>{requested ? 'Close' : 'Cancel'}</button>
        {#if !requested}
            <button class="btn danger" onclick={reset} disabled={!app.state?.device.ready}>Erase and reset</button>
        {/if}
    {/snippet}
</Dialog>
