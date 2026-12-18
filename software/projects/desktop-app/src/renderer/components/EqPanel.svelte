<script lang="ts">
    import RotateCcw from '@lucide/svelte/icons/rotate-ccw';
    import Card from './ui/Card.svelte';
    import Toggle from './ui/Toggle.svelte';
    import NumberField from './ui/NumberField.svelte';
    import { app } from '../lib/app-state.svelte';
    import { setting_edits } from '../lib/setting-edits.svelte';
    import { band_type, design, log_frequencies, magnitude_db, type Eq_Band } from '../lib/eq';
    import { clamp, format_hz, snap } from '../lib/format';
    import type { Setting } from '../../shared/types';

    const BAND_COLORS = ['var(--band-1)', 'var(--band-2)', 'var(--band-3)', 'var(--band-4)', 'var(--band-5)'];
    const F_MIN = 20;
    const F_MAX = 20000;
    const FREQ_GRID = [50, 100, 200, 500, 1000, 2000, 5000, 10000];
    const PAD = { left: 30, right: 10, top: 10, bottom: 20 };

    const settings = $derived(app.state?.device.settings ?? null);
    const has_enable = $derived(Boolean(settings?.['aud.eq.en']));
    const enabled = $derived(has_enable ? setting_edits.value('aud.eq.en') === true : true);

    interface Band_Meta {
        index: number;
        name: string;
        freq_key: string;
        gain_key: string;
        freq: Setting;
        gain: Setting;
    }

    const bands_meta = $derived.by(() => {
        const result: Band_Meta[] = [];
        for (let i = 0; settings?.[`aud.eq.${i}.gain`] && settings[`aud.eq.${i}.freq`]; i++) {
            const gain = settings[`aud.eq.${i}.gain`];
            result.push({
                index: i,
                name: gain.name.replace(/\s*Gain$/i, ''),
                freq_key: `aud.eq.${i}.freq`,
                gain_key: `aud.eq.${i}.gain`,
                freq: settings[`aud.eq.${i}.freq`],
                gain,
            });
        }
        return result;
    });

    const bands = $derived<Eq_Band[]>(
        bands_meta.map(meta => ({
            type: band_type(meta.index, bands_meta.length),
            freq: Number(setting_edits.value(meta.freq_key)),
            gain: Number(setting_edits.value(meta.gain_key)),
        }))
    );

    const gain_limit = $derived(Math.max(12, ...bands_meta.map(m => Math.abs(Number(m.gain.max ?? 12)))));

    // Plot geometry
    let width = $state(600);
    let height = $state(200);
    const plot_w = $derived(Math.max(1, width - PAD.left - PAD.right));
    const plot_h = $derived(Math.max(1, height - PAD.top - PAD.bottom));

    const x_of = (f: number) => PAD.left + (Math.log(f / F_MIN) / Math.log(F_MAX / F_MIN)) * plot_w;
    const f_of = (x: number) => F_MIN * Math.pow(F_MAX / F_MIN, (x - PAD.left) / plot_w);
    const y_of = (db: number) => PAD.top + ((gain_limit - db) / (2 * gain_limit)) * plot_h;
    const db_of = (y: number) => gain_limit - ((y - PAD.top) / plot_h) * 2 * gain_limit;

    const freqs = $derived(log_frequencies(F_MIN, F_MAX, Math.max(60, Math.round(plot_w / 3))));
    const band_curves = $derived(bands.map(band => {
        const c = design(band);
        return freqs.map(f => magnitude_db(c, f));
    }));
    const total = $derived(freqs.map((_, i) => band_curves.reduce((sum, curve) => sum + curve[i], 0)));

    function path(values: number[]) {
        return values
            .map((db, i) => `${i ? 'L' : 'M'}${x_of(freqs[i]).toFixed(1)},${y_of(clamp(db, -gain_limit, gain_limit)).toFixed(1)}`)
            .join('');
    }
    const total_path = $derived(path(total));
    const fill_path = $derived(`${total_path}L${x_of(F_MAX)},${y_of(0)}L${x_of(F_MIN)},${y_of(0)}Z`);

    // Editing
    let dragging = $state<number | null>(null);
    let svg = $state<SVGSVGElement>();

    function set_band(meta: Band_Meta, freq: number | null, gain: number | null) {
        if (freq !== null) {
            const next = snap(clamp(freq, Number(meta.freq.min), Number(meta.freq.max)), Number(meta.freq.step), Number(meta.freq.min));
            if (next !== setting_edits.value(meta.freq_key)) setting_edits.set(meta.freq_key, next);
        }
        if (gain !== null) {
            const next = snap(clamp(gain, Number(meta.gain.min), Number(meta.gain.max)), Number(meta.gain.step), Number(meta.gain.min));
            if (next !== setting_edits.value(meta.gain_key)) setting_edits.set(meta.gain_key, next);
        }
    }

    function pointer_to_plot(event: PointerEvent) {
        const rect = svg!.getBoundingClientRect();
        return { x: event.clientX - rect.left, y: event.clientY - rect.top };
    }

    function on_pointer_down(event: PointerEvent, meta: Band_Meta) {
        if (!enabled) return;
        dragging = meta.index;
        (event.currentTarget as Element).setPointerCapture(event.pointerId);
    }

    function on_pointer_move(event: PointerEvent, meta: Band_Meta) {
        if (dragging !== meta.index) return;
        const { x, y } = pointer_to_plot(event);
        set_band(meta, f_of(x), db_of(y));
    }

    function on_key(event: KeyboardEvent, meta: Band_Meta, band: Eq_Band) {
        const gain_step = Number(meta.gain.step) * (event.shiftKey ? 4 : 1);
        const freq_factor = event.shiftKey ? 1.1 : 1.02;
        const actions: Record<string, () => void> = {
            ArrowUp: () => set_band(meta, null, band.gain + gain_step),
            ArrowDown: () => set_band(meta, null, band.gain - gain_step),
            ArrowRight: () => set_band(meta, Math.max(band.freq * freq_factor, band.freq + Number(meta.freq.step)), null),
            ArrowLeft: () => set_band(meta, Math.min(band.freq / freq_factor, band.freq - Number(meta.freq.step)), null),
        };
        if (actions[event.key]) {
            event.preventDefault();
            actions[event.key]();
        }
    }

    function flatten() {
        for (const meta of bands_meta) set_band(meta, null, 0);
    }

    const gain_text = (gain: number) => `${gain > 0 ? '+' : ''}${gain.toFixed(1)} dB`;
</script>

<Card title="Equalizer" class="eq-card">
    {#snippet actions()}
        <button class="btn ghost small" onclick={flatten} disabled={!bands_meta.length || !enabled} title="Set all gains to 0 dB">
            <RotateCcw size={13} /> Flat
        </button>
        {#if has_enable}
            <span class="label switch-label">{enabled ? 'On' : 'Off'}</span>
            <Toggle checked={enabled} label="Enable equalizer" onchange={checked => setting_edits.set('aud.eq.en', checked)} />
        {/if}
    {/snippet}

    {#if bands_meta.length}
        <div class="plot glass" class:disabled={!enabled} bind:clientWidth={width} bind:clientHeight={height}>
            <svg bind:this={svg} {width} {height} role="group" aria-label="Equalizer response">
                <defs>
                    <linearGradient id="eq-fill" x1="0" x2="0" y1="0" y2="1">
                        <stop offset="0%" stop-color="var(--display)" stop-opacity="0.28" />
                        <stop offset="50%" stop-color="var(--display)" stop-opacity="0.02" />
                        <stop offset="100%" stop-color="var(--display)" stop-opacity="0.28" />
                    </linearGradient>
                </defs>

                {#each FREQ_GRID as f (f)}
                    <line class="grid" x1={x_of(f)} x2={x_of(f)} y1={PAD.top} y2={PAD.top + plot_h} />
                    <text class="axis" x={x_of(f)} y={height - 5} text-anchor="middle">{format_hz(f)}</text>
                {/each}
                {#each [-gain_limit, -gain_limit / 2, gain_limit / 2, gain_limit] as db (db)}
                    <line class="grid" x1={PAD.left} x2={PAD.left + plot_w} y1={y_of(db)} y2={y_of(db)} />
                    <text class="axis" x={PAD.left - 6} y={y_of(db) + 3} text-anchor="end">{db > 0 ? '+' : ''}{db}</text>
                {/each}
                <line class="zero" x1={PAD.left} x2={PAD.left + plot_w} y1={y_of(0)} y2={y_of(0)} />

                {#each band_curves as curve, i (i)}
                    <path class="band-curve" d={path(curve)} style:stroke={BAND_COLORS[i % BAND_COLORS.length]} />
                {/each}
                <path class="fill" d={fill_path} />
                <path class="total" d={total_path} />

                {#each bands_meta as meta, i (meta.index)}
                    {@const band = bands[i]}
                    <g
                        class="handle"
                        class:active={dragging === meta.index}
                        transform="translate({x_of(band.freq)} {y_of(band.gain)})"
                        style:--band={BAND_COLORS[i % BAND_COLORS.length]}
                        role="slider"
                        tabindex={enabled ? 0 : -1}
                        aria-label="{meta.name}: {format_hz(band.freq)} Hz, {gain_text(band.gain)}"
                        aria-valuenow={band.gain}
                        onpointerdown={event => on_pointer_down(event, meta)}
                        onpointermove={event => on_pointer_move(event, meta)}
                        onpointerup={() => (dragging = null)}
                        onpointercancel={() => (dragging = null)}
                        ondblclick={() => set_band(meta, null, 0)}
                        onkeydown={event => on_key(event, meta, band)}
                    >
                        <circle class="halo" r="15" />
                        <circle class="cap" r="9" />
                        <circle class="ring" r="9" />
                        <text y="3.5" text-anchor="middle">{i + 1}</text>
                        {#if dragging === meta.index}
                            <text class="drag-label num" y="-16" text-anchor="middle">{format_hz(band.freq)} Hz · {gain_text(band.gain)}</text>
                        {/if}
                    </g>
                {/each}
            </svg>
        </div>

        <div class="bands" style:grid-template-columns="repeat({bands_meta.length}, 1fr)">
            {#each bands_meta as meta, i (meta.index)}
                {@const band = bands[i]}
                <div class="band" style:--band={BAND_COLORS[i % BAND_COLORS.length]}>
                    <div class="band-name"><span class="swatch" aria-hidden="true"></span>{meta.name}</div>
                    <NumberField
                        label="{meta.name} frequency"
                        value={band.freq}
                        min={Number(meta.freq.min)}
                        max={Number(meta.freq.max)}
                        step={Number(meta.freq.step)}
                        unit="Hz"
                        disabled={!enabled}
                        onchange={value => set_band(meta, value, null)}
                    />
                    <NumberField
                        label="{meta.name} gain"
                        value={band.gain}
                        min={Number(meta.gain.min)}
                        max={Number(meta.gain.max)}
                        step={Number(meta.gain.step)}
                        unit="dB"
                        disabled={!enabled}
                        onchange={value => set_band(meta, null, value)}
                    />
                </div>
            {/each}
        </div>
    {:else}
        <p class="empty">This device has no equalizer.</p>
    {/if}
</Card>

<style>
    .small {
        height: 26px;
        padding: 0 9px;
        font-size: 11px;
    }

    .switch-label {
        color: var(--text-muted);
    }

    .plot {
        flex: 1;
        min-height: 160px;
        transition: opacity 150ms;
    }

    .plot.disabled {
        opacity: 0.45;
    }

    svg {
        position: absolute;
        inset: 0;
        overflow: visible;
        touch-action: none;
    }

    /* Scope graticule */
    .grid {
        stroke: var(--display-faint);
        stroke-width: 1;
        stroke-dasharray: 1 3;
    }

    .zero {
        stroke: var(--display-dim);
        stroke-width: 1;
        stroke-dasharray: 2 2;
        opacity: 0.6;
    }

    .axis {
        fill: var(--display-dim);
        font-family: var(--font-display-label);
        font-size: var(--display-label-size);
        letter-spacing: 0.05em;
    }

    .band-curve {
        fill: none;
        stroke-width: 1;
        stroke-opacity: 0.4;
    }

    .fill {
        fill: url(#eq-fill);
    }

    .total {
        fill: none;
        stroke: var(--display);
        stroke-width: 2.25;
        filter: drop-shadow(0 0 4px var(--display));
    }

    .handle {
        cursor: grab;
        outline: none;
    }

    .disabled .handle {
        cursor: default;
    }

    .handle.active {
        cursor: grabbing;
    }

    .halo {
        fill: var(--band);
        fill-opacity: 0;
        transition: fill-opacity 120ms;
    }

    .handle:hover .halo,
    .handle:focus-visible .halo,
    .handle.active .halo {
        fill-opacity: 0.18;
    }

    /* Knob cap with a colored index ring */
    .cap {
        fill: var(--button-bottom);
        stroke: #08080a;
        stroke-width: 1;
    }

    .ring {
        fill: none;
        stroke: var(--band);
        stroke-width: 2;
        filter: drop-shadow(0 0 3px var(--band));
    }

    .handle text {
        fill: var(--band);
        font-family: var(--font-seg7);
        font-size: 8px;
        pointer-events: none;
    }

    .handle .drag-label {
        fill: var(--display);
        font-family: var(--font-display-label);
        font-size: 11px;
        font-weight: 600;
        letter-spacing: 0.05em;
        paint-order: stroke;
        stroke: var(--glass);
        stroke-width: 4px;
    }

    .bands {
        display: grid;
        gap: 8px;
    }

    .band {
        display: flex;
        flex-direction: column;
        gap: 4px;
        min-width: 0;
    }

    .band-name {
        display: flex;
        align-items: center;
        gap: 6px;
        overflow: hidden;
        color: var(--text-secondary);
        font-family: var(--font-label);
        font-size: 11px;
        font-weight: 600;
        letter-spacing: 0.12em;
        text-transform: uppercase;
        white-space: nowrap;
    }

    /* Band indicator LED */
    .swatch {
        flex: none;
        width: 7px;
        height: 7px;
        border-radius: 50%;
        background: var(--band);
        box-shadow: 0 0 6px var(--band);
        font-size: 0;
    }

    .empty {
        margin: 0;
        color: var(--text-muted);
    }
</style>
