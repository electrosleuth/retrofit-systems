<script lang="ts">
    import { segment_text } from '../../lib/segment';

    // Glowing 7-segment numeric readout with faint unlit segments behind it.
    let { text, width = 0, size = 16, tone = 'display' }: {
        text: string;
        /** Minimum digit cells; unlit cells show as ghost segments. */
        width?: number;
        size?: number;
        tone?: 'display' | 'warn' | 'green' | 'red';
    } = $props();

    const parts = $derived(segment_text(text, width));
</script>

<span class="vfd {tone}" style:font-size="{size}px" aria-label={text}>
    <span class="ghost" aria-hidden="true">{parts.ghost}</span>
    <span class="lit" aria-hidden="true">{parts.lit}</span>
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
