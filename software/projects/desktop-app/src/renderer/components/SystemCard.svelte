<script lang="ts">
    import Card from './ui/Card.svelte';
    import Vfd from './ui/Vfd.svelte';
    import TempGauge from './TempGauge.svelte';
    import { app } from '../lib/app-state.svelte';
    import { centi_to_celsius, format_uptime } from '../lib/format';

    // Status keys with dedicated widgets; anything else the device reports is listed generically.
    const KNOWN_KEYS = new Set(['s.uptm', 's.rtmp', 's.btmp', 'a.lil', 'a.lir', 'a.lol', 'a.lor']);

    const status = $derived(app.state?.device.status ?? null);
    const attributes = $derived(app.state?.device.status_attributes ?? null);

    function number_value(key: string): number | null {
        const entry = status?.[key];
        return entry && typeof entry.val === 'number' ? entry.val : null;
    }

    const rcu_temp = $derived(number_value('s.rtmp'));
    const pcb_temp = $derived(number_value('s.btmp'));
    const uptime = $derived(number_value('s.uptm'));
    // "2d 04:12:09" -> days shown separately so the clock keeps a fixed width.
    const uptime_parts = $derived.by(() => {
        if (uptime === null) return { days: '', clock: '' };
        const text = format_uptime(uptime);
        const match = text.match(/^(\d+)d (.*)$/);
        return match ? { days: match[1], clock: match[2] } : { days: '', clock: text };
    });

    const other = $derived(
        Object.entries(status ?? {})
            .filter(([key]) => !KNOWN_KEYS.has(key))
            .map(([key, entry]) => ({
                key,
                name: attributes?.[key]?.name ?? key,
                value: entry.tp === 'f' && typeof entry.val === 'number' ? entry.val.toFixed(2) : String(entry.val),
            }))
    );
</script>

<Card title="System">
    <div class="gauges">
        <TempGauge label="RCU" celsius={rcu_temp === null ? null : centi_to_celsius(rcu_temp)} />
        <TempGauge label="Board" celsius={pcb_temp === null ? null : centi_to_celsius(pcb_temp)} />
    </div>
    <div class="uptime glass">
        <span class="label">Uptime</span>
        <span class="clock">
            {#if uptime_parts.days}
                <Vfd text={uptime_parts.days} size={13} /><span class="unit label">d</span>
            {/if}
            <Vfd text={uptime_parts.clock} width={6} placeholder="88:88:88" size={17} />
        </span>
    </div>
    {#if other.length}
        <dl>
            {#each other as row (row.key)}
                <dt>{row.name}</dt>
                <dd class="num">{row.value}</dd>
            {/each}
        </dl>
    {/if}
</Card>

<style>
    .gauges {
        display: flex;
        justify-content: space-around;
    }

    .uptime {
        display: flex;
        align-items: center;
        justify-content: space-between;
        padding: 9px 12px;
    }

    .uptime > .label {
        color: var(--display-dim);
        font-family: var(--font-display-label);
        font-size: var(--display-label-size);
    }

    .clock {
        display: flex;
        align-items: baseline;
        gap: 4px;
    }

    .unit {
        margin-right: 6px;
        color: var(--display-dim);
        font-family: var(--font-display-label);
    }

    dl {
        display: grid;
        grid-template-columns: 1fr auto;
        gap: 4px 12px;
        margin: 0;
        font-size: 12px;
    }

    dt {
        color: var(--text-muted);
    }

    dd {
        margin: 0;
        text-align: right;
    }
</style>
