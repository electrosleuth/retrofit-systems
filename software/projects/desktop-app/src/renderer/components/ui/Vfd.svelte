<script lang="ts">
    import { segment_text } from '../../lib/segment';

    // Glowing 7-segment numeric readout with faint unlit segments behind it.
    let { text, width = 0, placeholder = '', size = 16, tone = 'display' }: {
        text: string;
        /** Minimum digit cells; unlit cells show as ghost segments. */
        width?: number;
        /** Unlit pattern shown when `text` is empty, e.g. '88:88:88'. */
        placeholder?: string;
        size?: number;
        tone?: 'display' | 'warn' | 'green' | 'red';
    } = $props();

    const parts = $derived(segment_text(text, width, placeholder));
</script>

<!-- Decimal points get their own span so they can be spaced and enlarged; both layers get the
     same treatment so ghost and lit segments stay aligned. -->
{#snippet layer(chars: string, class_name: string)}
    <span class={class_name} aria-hidden="true">{#each chars.split(/(\.)/) as chunk, i (i)}{#if chunk === '.'}<span class="dot">.</span>{:else}{chunk}{/if}{/each}</span>
{/snippet}

<span class="vfd {tone}" style:font-size="{size}px" aria-label={text}>
    {@render layer(parts.ghost, 'ghost')}
    {@render layer(parts.lit, 'lit')}
</span>

<style>
    .vfd {
        --tone: var(--display);
        position: relative;
        display: inline-block;
        font-family: var(--font-seg7);
        font-weight: 700;
        line-height: 1;
        white-space: pre;
    }

    .warn { --tone: var(--warn); }
    .green { --tone: var(--led-green); }
    .red { --tone: var(--led-red); }

    /* DSEG's decimal point is a small glyph squeezed between digits; give it room and weight. */
    .dot {
        display: inline-block;
        margin: 0 0.07em 0 0.05em;
        transform: scale(1.35);
        transform-origin: 50% 85%;
    }

    .ghost {
        color: color-mix(in srgb, var(--tone) var(--display-ghost), transparent);
    }

    .lit {
        position: absolute;
        inset: 0;
        color: var(--tone);
        text-shadow: 0 0 var(--display-glow) color-mix(in srgb, var(--tone) 45%, transparent);
    }
</style>
