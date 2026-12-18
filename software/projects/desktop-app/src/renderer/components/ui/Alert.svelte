<script lang="ts">
    import type { Snippet } from 'svelte';
    import TriangleAlert from '@lucide/svelte/icons/triangle-exclamation-point';
    import CircleCheck from '@lucide/svelte/icons/circle-check';

    let { kind = 'error', children }: { kind?: 'error' | 'warning' | 'success'; children: Snippet } = $props();
</script>

<div class="alert {kind}" role={kind === 'error' ? 'alert' : 'status'}>
    {#if kind === 'success'}<CircleCheck size={16} />{:else}<TriangleAlert size={16} />{/if}
    <div>{@render children()}</div>
</div>

<style>
    .alert {
        --tone: var(--danger);
        display: flex;
        gap: 10px;
        padding: 10px 12px;
        border: 1px solid color-mix(in srgb, var(--tone) 40%, transparent);
        border-radius: var(--radius-sm);
        background: color-mix(in srgb, var(--tone) 10%, transparent);
        color: var(--text);
    }

    .alert :global(svg) {
        flex: none;
        margin-top: 1px;
        color: var(--tone);
    }

    .warning { --tone: var(--warn); }
    .success { --tone: var(--ok); }
</style>
