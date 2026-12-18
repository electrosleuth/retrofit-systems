<script lang="ts">
    import X from '@lucide/svelte/icons/x';
    import { toasts } from '../../lib/toasts.svelte';
</script>

<div class="toasts" aria-live="polite">
    {#each toasts.items as toast (toast.id)}
        <div class="toast {toast.kind}">
            <span>{toast.message}</span>
            <button class="close" onclick={() => toasts.dismiss(toast.id)} aria-label="Dismiss">
                <X size={14} />
            </button>
        </div>
    {/each}
</div>

<style>
    .toasts {
        position: fixed;
        z-index: 50;
        right: 16px;
        bottom: 16px;
        display: flex;
        flex-direction: column;
        gap: 8px;
        max-width: 380px;
    }

    .toast {
        display: flex;
        align-items: flex-start;
        gap: 10px;
        padding: 10px 12px;
        border: 1px solid var(--border-strong);
        border-left: 3px solid var(--brand-secondary);
        border-radius: var(--radius-sm);
        background: var(--surface-raised);
        color: var(--text-secondary);
        box-shadow: 0 8px 24px rgb(0 0 0 / 0.4);
    }

    .toast.error {
        border-left-color: var(--danger);
    }

    .close {
        flex: none;
        padding: 0;
        border: 0;
        background: none;
        color: var(--text-muted);
        cursor: pointer;
    }
</style>
