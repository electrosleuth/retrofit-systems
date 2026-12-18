<script lang="ts">
    import Vfd from './ui/Vfd.svelte';
    import { app } from '../lib/app-state.svelte';
    import { centi_to_db } from '../lib/format';
    import { METER_MIN_DB, METER_TICKS_DB, db_to_fraction, new_channel, step_channel, type Meter_Channel } from '../lib/meter';

    const GROUPS = [
        { title: 'IN', keys: ['a.lil', 'a.lir'] },
        { title: 'OUT', keys: ['a.lol', 'a.lor'] },
    ] as const;
    const KEYS = GROUPS.flatMap(g => g.keys);

    const status = $derived(app.state?.device.status ?? null);
    const available = $derived(KEYS.every(key => typeof status?.[key]?.val === 'number'));

    let channels = $state<Record<string, Meter_Channel>>(Object.fromEntries(KEYS.map(k => [k, new_channel()])));

    function target_db(key: string): number {
        const val = status?.[key]?.val;
        return typeof val === 'number' ? centi_to_db(val) : METER_MIN_DB;
    }

    $effect(() => {
        let frame = 0;
        let last = performance.now();
        const tick = (now: number) => {
            const dt = Math.min(100, now - last);
            last = now;
            const next: Record<string, Meter_Channel> = {};
            for (const key of KEYS) {
                next[key] = step_channel(channels[key], target_db(key), dt, now);
            }
            channels = next;
            frame = requestAnimationFrame(tick);
        };
        frame = requestAnimationFrame(tick);
        return () => cancelAnimationFrame(frame);
    });

    // LED ladder: levels snap to whole segments.
    const SEGMENTS = 30;
    const lit_segments = (db: number) => Math.floor(db_to_fraction(db) * SEGMENTS);
    const format_db = (db: number) => (db <= METER_MIN_DB ? '' : db.toFixed(0));
</script>

<div class="meters glass" class:unavailable={!available} style:--segments={SEGMENTS}>
    <div class="scale" aria-hidden="true">
        {#each METER_TICKS_DB as tick (tick)}
            <span style:bottom="{db_to_fraction(tick) * 100}%">{tick}</span>
        {/each}
    </div>
    {#each GROUPS as group (group.title)}
        <div class="group">
            <div class="bars">
                {#each group.keys as key (key)}
                    {@const ch = channels[key]}
                    {@const lit = lit_segments(ch.level_db)}
                    {@const peak = Math.max(lit, lit_segments(ch.peak_db))}
                    <div class="ladder" role="meter" aria-label="{group.title} {key.endsWith('l') ? 'left' : 'right'}"
                        aria-valuemin={METER_MIN_DB} aria-valuemax={0} aria-valuenow={Math.round(ch.level_db)}>
                        <!-- Covers dim the unlit segments: everything above the peak segment, and
                             the gap between the lit level and the peak. -->
                        <div class="cover" style:top="0" style:height="{(1 - peak / SEGMENTS) * 100}%"></div>
                        <div class="cover" style:bottom="{(lit / SEGMENTS) * 100}%" style:height="{(Math.max(0, peak - 1 - lit) / SEGMENTS) * 100}%"></div>
                    </div>
                {/each}
            </div>
            <div class="readout">
                {#each group.keys as key (key)}
                    <Vfd text={format_db(channels[key].peak_db)} width={2} size={9} />
                {/each}
            </div>
            <div class="label">{group.title}</div>
        </div>
    {/each}
</div>

<style>
    .meters {
        display: flex;
        gap: 10px;
        height: 100%;
        min-height: 180px;
        padding: 12px 12px 8px 6px;
    }

    .unavailable {
        opacity: 0.35;
    }

    .scale {
        position: relative;
        width: 22px;
        /* Align with the ladder area above the readout and label rows. */
        margin-bottom: 38px;
        color: var(--display-dim);
        font-family: var(--font-display-label);
        font-size: var(--display-label-size);
        text-align: right;
    }

    .scale span {
        position: absolute;
        right: 0;
        transform: translateY(50%);
    }

    .group {
        display: flex;
        flex-direction: column;
        align-items: center;
        gap: 5px;
    }

    .group .label {
        color: var(--display-dim);
        font-family: var(--font-display-label);
        font-size: var(--display-label-size);
    }

    .bars {
        display: flex;
        flex: 1;
        gap: 5px;
    }

    /* Each ladder is masked into equal segments; the gradient stays fixed to the dB scale. */
    .ladder {
        --colors: linear-gradient(
            to top,
            var(--meter-low) 0%,
            var(--meter-low) 70%,
            var(--meter-mid) 80%,
            var(--meter-mid) 90%,
            var(--meter-high) 90%
        );
        position: relative;
        width: 12px;
        background: var(--colors);
        filter: drop-shadow(0 0 2px rgb(255 255 255 / 0.15));
        mask: linear-gradient(to top, #000 calc(100% - 1.5px), transparent 0) 0 0 / 100% calc(100% / var(--segments)) repeat-y;
    }

    .cover {
        position: absolute;
        left: 0;
        right: 0;
        background: rgb(5 9 9 / 0.88);
    }

    .readout {
        display: flex;
        gap: 5px;
    }
</style>
