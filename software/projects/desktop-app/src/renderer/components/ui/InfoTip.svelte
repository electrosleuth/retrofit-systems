<script lang="ts">
    import Info from '@lucide/svelte/icons/info';
    import Tooltip from './Tooltip.svelte';

    let { text }: { text: string } = $props();
</script>

<Tooltip {text}>
    <button type="button" class="tip" aria-label={text}>
        <Info size={13} />
    </button>
</Tooltip>

<style>
    .tip {
        display: inline-flex;
        padding: 0;
        border: 0;
        background: none;
        color: var(--text-muted);
        cursor: help;
    }

    .tip:hover,
    .tip:focus-visible {
        color: var(--brand-secondary);
    }
</style>
