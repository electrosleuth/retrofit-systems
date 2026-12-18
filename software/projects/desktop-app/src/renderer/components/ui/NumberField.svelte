<script lang="ts">
    import Vfd from './Vfd.svelte';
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

<!-- Shows a Vfd readout (with spaced decimal points) until focused, then the raw input text. -->
<label class="number" class:editing class:disabled>
    <span class="field-wrap">
        {#if !editing}
            <span class="readout"><Vfd text={value.toFixed(decimals)} size={12} /></span>
        {/if}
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
    </span>
    {#if unit}<span class="unit">{unit}</span>{/if}
</label>

<style>
    /* Miniature display window with 7-segment digits */
    .number {
        display: flex;
        align-items: center;
        height: 28px;
        border: 1px solid var(--glass-edge);
        border-radius: 4px;
        background: var(--glass);
        box-shadow: inset 0 2px 5px rgb(0 0 0 / 0.75), 0 1px 0 rgb(255 255 255 / 0.05);
    }

    .number:focus-within {
        border-color: color-mix(in srgb, var(--accent) 60%, transparent);
    }

    .readout {
        position: absolute;
        right: 4px;
        display: flex;
        align-items: center;
        height: 100%;
        pointer-events: none;
    }

    .disabled .readout {
        opacity: 0.5;
    }

    .field-wrap {
        position: relative;
        display: flex;
        flex: 1;
        min-width: 0;
        height: 100%;
    }

    /* The Vfd readout stands in for the input text until the field is focused. */
    .number:not(.editing) input {
        color: transparent;
        text-shadow: none;
    }

    input {
        width: 100%;
        min-width: 0;
        padding: 0 4px 0 8px;
        border: 0;
        background: none;
        color: var(--display);
        font-family: var(--font-seg7);
        font-size: 12px;
        text-align: right;
        text-shadow: 0 0 5px color-mix(in srgb, var(--display) 50%, transparent);
        outline: none;
        user-select: text;
    }

    input:disabled {
        opacity: 0.5;
    }

    .unit {
        padding-right: 8px;
        color: var(--display-dim);
        font-family: var(--font-display-label);
        font-size: var(--display-label-size);
        letter-spacing: 0.05em;
    }
</style>
