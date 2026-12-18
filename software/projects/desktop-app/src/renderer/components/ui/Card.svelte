<script lang="ts">
    import type { Snippet } from 'svelte';

    let { title, actions, children, class: class_name = '' }: {
        title?: string;
        actions?: Snippet;
        children: Snippet;
        class?: string;
    } = $props();
</script>

<section class="card {class_name}">
    {#if title || actions}
        <header>
            {#if title}<h2 class="label">{title}</h2>{/if}
            <span class="rule" aria-hidden="true"></span>
            {#if actions}<div class="actions">{@render actions()}</div>{/if}
        </header>
    {/if}
    {@render children()}
</section>

<style>
    /* Faceplate: subtly brushed panel with beveled edges. */
    .card {
        position: relative;
        display: flex;
        flex-direction: column;
        gap: 10px;
        min-width: 0;
        padding: 14px 16px;
        border: 1px solid var(--panel-edge);
        border-radius: var(--radius);
        background:
            repeating-linear-gradient(90deg, rgb(255 255 255 / 0.012) 0 1px, transparent 1px 3px),
            linear-gradient(180deg, var(--panel-top), var(--panel-bottom));
        box-shadow:
            inset 0 1px 0 var(--panel-highlight),
            inset 0 -1px 0 rgb(0 0 0 / 0.4),
            0 2px 6px rgb(0 0 0 / 0.35);
    }

    header {
        display: flex;
        align-items: center;
        gap: 10px;
        min-height: 20px;
    }

    h2 {
        flex: none;
        margin: 0;
    }

    /* Engraved rule after the title */
    .rule {
        flex: 1;
        height: 2px;
        border-top: 1px solid rgb(0 0 0 / 0.55);
        border-bottom: 1px solid rgb(255 255 255 / 0.05);
    }

    .actions {
        display: flex;
        align-items: center;
        gap: 8px;
    }
</style>
