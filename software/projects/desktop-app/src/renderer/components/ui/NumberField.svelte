<script lang="ts">
    import { clamp, decimals_for_step, snap } from '../../lib/format';

    let { value, min, max, step, unit = '', label, disabled = false, onchange }: {
        value: number;
        min: number;
        max: number;
        step: number;
        unit?: string;
        label: string;
        disabled?: boolean;
        onchange: (value: number) => void;
    } = $props();

    const decimals = $derived(decimals_for_step(step));
    let editing = $state(false);
    let text = $state('');

    function commit() {
        editing = false;
        const parsed = Number(text);
        if (text.trim() === '' || !Number.isFinite(parsed)) {
            return;
        }
        const next = snap(clamp(parsed, min, max), step, min);
        if (next !== value) {
            onchange(next);
        }
    }
</script>

<label class="number">
    <input
        class="num"
        inputmode="decimal"
        aria-label={label}
        {disabled}
        value={editing ? text : value.toFixed(decimals)}
        onfocus={event => { editing = true; text = value.toFixed(decimals); event.currentTarget.select(); }}
        oninput={event => (text = event.currentTarget.value)}
        onblur={commit}
        onkeydown={event => {
            if (event.key === 'Enter') event.currentTarget.blur();
            if (event.key === 'Escape') { editing = false; event.currentTarget.blur(); }
        }}
    />
    {#if unit}<span class="unit">{unit}</span>{/if}
</label>

<style>
    .number {
        display: flex;
        align-items: center;
        height: 26px;
        border: 1px solid var(--border);
        border-radius: var(--radius-sm);
        background: var(--bg);
    }

    .number:focus-within {
        border-color: var(--brand-secondary);
    }

    input {
        width: 100%;
        min-width: 0;
        padding: 0 4px 0 8px;
        border: 0;
        background: none;
        font-size: 13px;
        font-weight: 600;
        text-align: right;
        outline: none;
        user-select: text;
    }

    .unit {
        padding-right: 8px;
        color: var(--text-muted);
        font-size: 11px;
    }
</style>
