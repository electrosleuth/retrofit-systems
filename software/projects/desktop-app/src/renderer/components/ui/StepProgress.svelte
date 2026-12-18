<script lang="ts">
    let { label, progress = null }: {
        label: string;
        /** 0–100, or null for indeterminate. */
        progress?: number | null;
    } = $props();
</script>

<div class="step">
    <div class="row">
        <span>{label}</span>
        {#if progress !== null}<span class="num">{progress.toFixed(0)}%</span>{/if}
    </div>
    <div class="progress" class:indeterminate={progress === null}>
        <div style:width="{progress ?? 35}%"></div>
    </div>
</div>

<style>
    .step {
        display: flex;
        flex-direction: column;
        gap: 6px;
    }

    .row {
        display: flex;
        justify-content: space-between;
        color: var(--text);
        font-weight: 500;
    }

    .indeterminate > div {
        animation: slide 1.2s ease-in-out infinite;
    }

    @keyframes slide {
        from { transform: translateX(-100%); }
        to { transform: translateX(300%); }
    }
</style>
