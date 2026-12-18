<script lang="ts">
    let { label, celsius, min = 0, max = 100, warn = 70, critical = 85 }: {
        label: string;
        celsius: number | null;
        min?: number;
        max?: number;
        /** Thresholds (°C) for the warning and critical colors. */
        warn?: number;
        critical?: number;
    } = $props();

    // 240° arc opening at the bottom.
    const SWEEP = 240;
    const R = 34;
    const CX = 40;
    const CY = 40;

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
    const fraction = $derived(celsius === null ? 0 : Math.min(1, Math.max(0, (celsius - min) / (max - min))));
    const tone = $derived(
        celsius === null ? 'none' : celsius >= critical ? 'critical' : celsius >= warn ? 'warn' : 'ok'
    );
</script>

<div class="gauge {tone}">
    <svg viewBox="0 0 80 72" aria-hidden="true">
        <path class="track" d={arc(start, start + SWEEP)} />
        {#if fraction > 0}
            <path class="value" d={arc(start, start + SWEEP * fraction)} />
        {/if}
    </svg>
    <div class="readout num">
        {#if celsius === null}—{:else}{celsius.toFixed(1)}<small>°C</small>{/if}
    </div>
    <div class="caption label">{label}</div>
</div>

<style>
    .gauge {
        --tone: var(--text-muted);
        position: relative;
        display: flex;
        flex-direction: column;
        align-items: center;
    }

    .ok { --tone: var(--brand-secondary); }
    .warn { --tone: var(--warn); }
    .critical { --tone: var(--danger); }

    svg {
        width: 84px;
        height: 76px;
    }

    path {
        fill: none;
        stroke-width: 6;
        stroke-linecap: round;
    }

    .track {
        stroke: var(--border);
    }

    .value {
        stroke: var(--tone);
        filter: drop-shadow(0 0 4px color-mix(in srgb, var(--tone) 50%, transparent));
        transition: d 300ms ease-out;
    }

    .readout {
        position: absolute;
        top: 28px;
        font-size: 17px;
        font-weight: 600;
    }

    small {
        color: var(--text-muted);
        font-size: 11px;
    }

    .caption {
        margin-top: -10px;
    }
</style>
