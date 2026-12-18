<script lang="ts">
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

    const format_db = (db: number) => (db <= METER_MIN_DB ? '-∞' : db.toFixed(0));
</script>

<div class="meters" class:unavailable={!available}>
    <div class="scale num" aria-hidden="true">
        {#each METER_TICKS_DB as tick (tick)}
            <span style:bottom="{db_to_fraction(tick) * 100}%">{tick}</span>
        {/each}
    </div>
    {#each GROUPS as group (group.title)}
        <div class="group">
            <div class="bars">
                {#each group.keys as key (key)}
                    {@const ch = channels[key]}
                    <div class="bar" role="meter" aria-label="{group.title} {key.endsWith('l') ? 'left' : 'right'}"
                        aria-valuemin={METER_MIN_DB} aria-valuemax={0} aria-valuenow={Math.round(ch.level_db)}>
                        <div class="cover" style:height="{(1 - db_to_fraction(ch.level_db)) * 100}%"></div>
                        <div class="peak" style:bottom="{db_to_fraction(ch.peak_db) * 100}%"></div>
                    </div>
                {/each}
            </div>
            <div class="readout num">
                {#each group.keys as key (key)}
                    <span>{format_db(channels[key].peak_db)}</span>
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
    }

    .unavailable {
        opacity: 0.35;
    }

    .scale {
        position: relative;
        width: 22px;
        /* Align with the bar area above the readout and label rows. */
        margin-bottom: 40px;
        color: var(--text-muted);
        font-size: 10px;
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
        gap: 4px;
    }

    .bars {
        display: flex;
        flex: 1;
        gap: 4px;
    }

    .bar {
        position: relative;
        width: 14px;
        border-radius: 3px;
        background: linear-gradient(
            to top,
            var(--meter-low) 0%,
            var(--meter-low) 70%,
            var(--meter-mid) 85%,
            var(--meter-high) 100%
        );
        overflow: hidden;
    }

    .cover {
        position: absolute;
        inset: 0 0 auto;
        background: var(--bg);
    }

    .peak {
        position: absolute;
        left: 0;
        right: 0;
        height: 2px;
        background: var(--text);
        opacity: 0.85;
    }

    .readout {
        display: flex;
        gap: 4px;
        color: var(--text-secondary);
        font-size: 11px;
    }

    .readout span {
        width: 14px;
        text-align: center;
    }
</style>
