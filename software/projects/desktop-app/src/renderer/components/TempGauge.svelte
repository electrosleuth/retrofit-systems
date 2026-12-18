<script lang="ts">
    import Vfd from './ui/Vfd.svelte';

    let { label, celsius, min = 0, max = 100, warn = 70, critical = 85 }: {
        label: string;
        celsius: number | null;
        min?: number;
        max?: number;
        /** Thresholds (°C) for the warning and critical colors. */
        warn?: number;
        critical?: number;
    } = $props();

    // 240° arc opening at the bottom, drawn as discrete segments.
    const SWEEP = 240;
    const R = 34;
    const CX = 40;
    const CY = 40;
    const SEGMENTS = 24;
    // Always mark at least this many top segments as the red zone.
    const MIN_RED_SEGMENTS = 2;

    function point(angle_deg: number) {
        const a = ((angle_deg - 90) * Math.PI) / 180;
        return [CX + R * Math.cos(a), CY + R * Math.sin(a)];
    }

    function arc(from_deg: number, to_deg: number) {
        const [x1, y1] = point(from_deg);
        const [x2, y2] = point(to_deg);
        const large = to_deg - from_deg > 180 ? 1 : 0;
        return `M ${x1} ${y1} A ${R} ${R} 0 ${large} 1 ${x2} ${y2}`;
    }

    const start = -SWEEP / 2;
    const segment_deg = SWEEP / SEGMENTS;
    const fraction = $derived(celsius === null ? 0 : Math.min(1, Math.max(0, (celsius - min) / (max - min))));
    const lit = $derived(Math.round(fraction * SEGMENTS));
    // Red zone: segments starting at or above `critical`, and never fewer than the top two.
    const red_from = $derived(
        Math.min(SEGMENTS - MIN_RED_SEGMENTS, Math.ceil(((critical - min) / (max - min)) * SEGMENTS))
    );
    const tone = $derived(
        celsius === null ? 'display' : celsius >= critical ? 'red' : celsius >= warn ? 'warn' : 'display'
    );
</script>

<div class="gauge {tone}">
    <svg viewBox="0 0 80 72" aria-hidden="true">
        {#each { length: SEGMENTS } as _, i (i)}
            <path class="segment" class:lit={i < lit} class:red-zone={i >= red_from} d={arc(start + i * segment_deg + 1.2, start + (i + 1) * segment_deg - 1.2)} />
        {/each}
    </svg>
    <div class="readout">
        <Vfd text={celsius === null ? '' : celsius.toFixed(1)} width={3} placeholder="88.8" size={15} tone={tone} />
    </div>
    <div class="caption label">{label} <span class="unit">°C</span></div>
</div>

<style>
    .gauge {
        --tone: var(--display);
        position: relative;
        display: flex;
        flex-direction: column;
        align-items: center;
    }

    .warn { --tone: var(--warn); }
    .red { --tone: var(--led-red); }

    svg {
        width: 84px;
        height: 76px;
    }

    .segment {
        fill: none;
        stroke: color-mix(in srgb, var(--tone) 10%, transparent);
        stroke-width: 6;
    }

    .segment.lit {
        stroke: var(--tone);
        filter: drop-shadow(0 0 2px color-mix(in srgb, var(--tone) 70%, transparent));
    }

    /* Red zone stays visible when unlit, like a redline on a dash gauge. */
    .segment.red-zone {
        stroke: color-mix(in srgb, var(--led-red) 28%, transparent);
    }

    .segment.red-zone.lit {
        stroke: var(--led-red);
        filter: drop-shadow(0 0 2px color-mix(in srgb, var(--led-red) 70%, transparent));
    }

    .readout {
        position: absolute;
        top: 31px;
    }

    .caption {
        margin-top: -10px;
    }

    .unit {
        letter-spacing: 0.02em;
        text-transform: none;
    }
</style>
