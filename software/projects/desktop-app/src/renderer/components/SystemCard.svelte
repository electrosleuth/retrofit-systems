<script lang="ts">
    import Timer from '@lucide/svelte/icons/timer';
    import Card from './ui/Card.svelte';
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
    <div class="uptime">
        <Timer size={14} />
        <span class="label">Uptime</span>
        <span class="num value">{uptime === null ? '—' : format_uptime(uptime)}</span>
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
        gap: 8px;
        padding: 8px 10px;
        border-radius: var(--radius-sm);
        background: var(--bg);
        color: var(--text-muted);
    }

    .value {
        margin-left: auto;
        color: var(--text);
        font-size: 15px;
        font-weight: 600;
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
