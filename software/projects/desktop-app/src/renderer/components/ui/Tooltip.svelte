<script lang="ts">
    import type { Snippet } from 'svelte';

    let { text, placement = 'top', align = 'center', children }: {
        text: string;
        placement?: 'top' | 'bottom';
        /** 'start' anchors the bubble's left edge to the trigger, for triggers near the window edge. */
        align?: 'center' | 'start';
        children: Snippet;
    } = $props();
</script>

<span class="wrap">
    {@render children()}
    <span class="bubble {placement} {align}" role="tooltip">{text}</span>
</span>

<style>
    .wrap {
        position: relative;
        display: inline-flex;
    }

    .bubble {
        position: absolute;
        z-index: 20;
        left: 50%;
        width: max-content;
        max-width: 260px;
        padding: 8px 10px;
        border: 1px solid var(--border-strong);
        border-radius: var(--radius-sm);
        background: var(--surface-raised);
        color: var(--text-secondary);
        font-size: 12px;
        font-weight: 400;
        line-height: 1.4;
        letter-spacing: normal;
        text-transform: none;
        white-space: normal;
        box-shadow: 0 8px 24px rgb(0 0 0 / 0.4);
        opacity: 0;
        pointer-events: none;
        transition: opacity 120ms 200ms, transform 120ms 200ms;
    }

    .bubble.top {
        bottom: calc(100% + 8px);
        transform: translate(-50%, 4px);
    }

    .bubble.bottom {
        top: calc(100% + 8px);
        transform: translate(-50%, -4px);
    }

    .wrap:hover .bubble,
    .wrap:focus-within .bubble {
        opacity: 1;
        transform: translate(-50%, 0);
    }

    .bubble.start {
        left: 0;
        transform: translate(0, 4px);
    }

    .wrap:hover .bubble.start,
    .wrap:focus-within .bubble.start {
        transform: translate(0, 0);
    }
</style>
