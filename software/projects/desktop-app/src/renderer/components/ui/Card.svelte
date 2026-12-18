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
            {#if actions}<div class="actions">{@render actions()}</div>{/if}
        </header>
    {/if}
    {@render children()}
</section>

<style>
    .card {
        display: flex;
        flex-direction: column;
        gap: 10px;
        min-width: 0;
        padding: 14px 16px;
        border: 1px solid var(--border);
        border-radius: var(--radius);
        background: var(--surface);
    }

    header {
        display: flex;
        align-items: center;
        justify-content: space-between;
        gap: 8px;
        min-height: 20px;
    }

    h2 {
        margin: 0;
    }

    .actions {
        display: flex;
        align-items: center;
        gap: 8px;
    }
</style>
