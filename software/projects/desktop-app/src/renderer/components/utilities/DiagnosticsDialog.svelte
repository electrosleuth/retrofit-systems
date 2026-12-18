<script lang="ts">
    import { untrack } from 'svelte';
    import Dialog from '../ui/Dialog.svelte';
    import Alert from '../ui/Alert.svelte';
    import StepProgress from '../ui/StepProgress.svelte';
    import { app } from '../../lib/app-state.svelte';
    import { rs1, error_message } from '../../lib/bridge';
    import { toasts } from '../../lib/toasts.svelte';
    import type { Diagnostics_Section } from '../../../shared/types';

    let { open, onclose }: { open: boolean; onclose: () => void } = $props();

    const STAGE_LABELS: Partial<Record<Diagnostics_Section['stage'], string>> = {
        summary: 'Reading crash summary',
        customerInfo: 'Diagnostics collected',
        compressing: 'Compressing report',
        saving: 'Saving report',
        complete: 'Report saved',
    };

    const diag = $derived(app.state?.diagnostics);
    const crash_count = $derived(Number(app.state?.device.info?.crashTot ?? 0));

    let running = $state(false);
    let error = $state<string | null>(null);
    let name = $state('');
    let email = $state('');
    let notes = $state('');

    // Clear stale errors when the dialog opens. Track only `open`; reacting to `running` would
    // hide an error as soon as the failed collection ends.
    $effect(() => {
        if (open && !untrack(() => running)) {
            untrack(() => (error = null));
        }
    });

    // The main process resets the section right after 'complete', so remember that it happened.
    let saved = $state(false);
    $effect(() => {
        if (running && diag?.stage === 'complete') {
            saved = true;
        }
    });

    async function start() {
        running = true;
        saved = false;
        error = null;
        try {
            await rs1.collect_diagnostics();
            if (saved) {
                toasts.show('Diagnostic report saved.', 'info');
                name = email = notes = '';
                onclose();
            }
        } catch (e) {
            error = error_message(e);
        } finally {
            running = false;
        }
    }

    function submit() {
        rs1.submit_customer_info({ name, email, notes }).catch(e => (error = error_message(e)));
    }

    function close() {
        if (running) {
            rs1.cancel_diagnostics();
        }
        onclose();
    }
</script>

<Dialog {open} title="Collect diagnostics" onclose={close}>
    {#if error}
        <Alert>{error}</Alert>
    {/if}

    {#if !running}
        <p>
            Collects current status, logs{crash_count ? `, and ${crash_count} crash report${crash_count === 1 ? '' : 's'}` : ''}
            into a ZIP file you can send to Electrosleuth support.
        </p>
    {:else if diag?.stage === 'customerInfo'}
        <p>Describe the issue as best you can. Name and email are optional, in case we need to follow up.</p>
        <div class="form">
            <label>Name <input class="field" bind:value={name} placeholder="Optional" /></label>
            <label>Email <input class="field" type="email" bind:value={email} placeholder="Optional" /></label>
            <label class="wide">Description <textarea class="field" rows="4" bind:value={notes}></textarea></label>
        </div>
    {:else}
        <StepProgress label={diag?.description || STAGE_LABELS[diag?.stage ?? 'summary'] || 'Collecting'} progress={diag?.stage === 'collecting' ? diag.progress : null} />
    {/if}

    {#snippet footer()}
        <button class="btn" onclick={close}>{running ? 'Cancel' : 'Close'}</button>
        {#if !running}
            <button class="btn primary" onclick={start} disabled={!app.state?.device.ready}>Start</button>
        {:else if diag?.stage === 'customerInfo'}
            <button class="btn primary" onclick={submit}>Save report…</button>
        {/if}
    {/snippet}
</Dialog>

<style>
    p {
        margin: 0;
    }

    .form {
        display: grid;
        grid-template-columns: 1fr 1fr;
        gap: 10px;
    }

    label {
        display: flex;
        flex-direction: column;
        gap: 4px;
        color: var(--text-muted);
        font-size: 12px;
    }

    .wide {
        grid-column: 1 / -1;
    }
</style>
