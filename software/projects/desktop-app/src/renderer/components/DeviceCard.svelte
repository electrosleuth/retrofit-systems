<script lang="ts">
    import Copy from '@lucide/svelte/icons/copy';
    import Check from '@lucide/svelte/icons/check';
    import Card from './ui/Card.svelte';
    import { app } from '../lib/app-state.svelte';

    const info = $derived(app.state?.device.info ?? null);
    let copied = $state(false);

    const rows = $derived([
        { label: 'Model', value: info?.model },
        { label: 'Serial', value: info?.serial, copy: true },
        { label: 'Host', value: info?.hostName },
        { label: 'Bluetooth FW', value: info?.fwversion },
        { label: 'RCU FW', value: info?.rcuFwVer || (info ? 'N/A' : undefined) },
    ]);

    async function copy(text: string) {
        await navigator.clipboard.writeText(text);
        copied = true;
        setTimeout(() => (copied = false), 1200);
    }
</script>

<Card title="Device">
    <dl>
        {#each rows as row (row.label)}
            <dt class="label">{row.label}</dt>
            <dd class="num" class:empty={!row.value} title={row.value ?? ''}>
                {#if row.copy && row.value}
                    <button class="copy" onclick={() => copy(String(row.value))} aria-label="Copy serial number">
                        {#if copied}<Check size={12} />{:else}<Copy size={12} />{/if}
                    </button>
                {/if}
                <span>{row.value ?? '—'}</span>
            </dd>
        {/each}
    </dl>
</Card>

<style>
    dl {
        display: grid;
        grid-template-columns: auto 1fr;
        align-items: center;
        gap: 7px 12px;
        margin: 0;
    }

    dt {
        font-size: 10px;
    }

    dd {
        display: flex;
        align-items: center;
        justify-content: flex-end;
        gap: 6px;
        min-width: 0;
        margin: 0;
        font-weight: 600;
        user-select: text;
    }

    dd span {
        overflow: hidden;
        text-overflow: ellipsis;
        white-space: nowrap;
    }

    dd.empty {
        color: var(--text-muted);
        font-weight: 400;
    }

    .copy {
        display: inline-flex;
        padding: 0;
        border: 0;
        background: none;
        color: var(--text-muted);
        cursor: pointer;
    }

    .copy:hover {
        color: var(--accent);
    }
</style>
