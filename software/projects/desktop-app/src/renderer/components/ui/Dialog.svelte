<script lang="ts">
    import type { Snippet } from 'svelte';
    import X from '@lucide/svelte/icons/x';

    let { open, title, closable = true, onclose, children, footer }: {
        open: boolean;
        title: string;
        /** When false, Escape and the close button are ignored (e.g. during an update). */
        closable?: boolean;
        onclose: () => void;
        children: Snippet;
        footer?: Snippet;
    } = $props();

    let dialog: HTMLDialogElement;

    $effect(() => {
        if (open && !dialog.open) {
            dialog.showModal();
        } else if (!open && dialog.open) {
            dialog.close();
        }
    });

    function request_close(event?: Event) {
        event?.preventDefault();
        if (closable) {
            onclose();
        }
    }
</script>

<dialog bind:this={dialog} oncancel={request_close} aria-labelledby="dialog-title">
    <header>
        <h2 id="dialog-title">{title}</h2>
        <button class="btn ghost icon" onclick={() => request_close()} disabled={!closable} aria-label="Close">
            <X size={16} />
        </button>
    </header>
    <div class="body">
        {@render children()}
    </div>
    {#if footer}
        <footer>{@render footer()}</footer>
    {/if}
</dialog>

<style>
    dialog {
        width: min(480px, calc(100vw - 48px));
        padding: 0;
        border: 1px solid var(--border-strong);
        border-radius: var(--radius);
        background: var(--surface);
        color: var(--text);
        box-shadow: 0 24px 64px rgb(0 0 0 / 0.5);
    }

    dialog::backdrop {
        background: rgb(10 10 16 / 0.6);
        backdrop-filter: blur(2px);
    }

    header {
        display: flex;
        align-items: center;
        justify-content: space-between;
        padding: 14px 16px 0;
    }

    h2 {
        margin: 0;
        font-size: 17px;
        font-weight: 600;
    }

    .icon {
        width: 32px;
        padding: 0;
    }

    .body {
        display: flex;
        flex-direction: column;
        gap: 12px;
        padding: 12px 16px 16px;
        color: var(--text-secondary);
        line-height: 1.45;
    }

    footer {
        display: flex;
        justify-content: flex-end;
        gap: 8px;
        padding: 12px 16px;
        border-top: 1px solid var(--border);
    }
</style>
