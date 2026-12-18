<script lang="ts">
    import Toggle from './ui/Toggle.svelte';
    import Slider from './ui/Slider.svelte';
    import Vfd from './ui/Vfd.svelte';
    import { setting_edits } from '../lib/setting-edits.svelte';
    import { decimals_for_step } from '../lib/format';
    import type { Setting } from '../../shared/types';

    let { key, setting, label }: { key: string; setting: Setting; label: string } = $props();

    const value = $derived(setting_edits.value(key));
    const step = $derived(typeof setting.step === 'number' && setting.step > 0 ? setting.step : 1);
    const decimals = $derived(setting.numdec ?? decimals_for_step(step));

    function set_number(next: number) {
        setting_edits.set(key, setting.type === 'int' ? Math.round(next) : next);
    }
</script>

{#if setting.type === 'bool'}
    <Toggle checked={value === true} {label} onchange={checked => setting_edits.set(key, checked)} />
{:else if setting.enums?.length}
    {#if setting.enums.length <= 3}
        <div class="segmented" role="radiogroup" aria-label={label}>
            {#each setting.enums as option, index (index)}
                <button role="radio" aria-checked={value === index} onclick={() => set_number(index)}>{option}</button>
            {/each}
        </div>
    {:else}
        <select class="field" aria-label={label} value={value} onchange={event => set_number(Number(event.currentTarget.value))}>
            {#each setting.enums as option, index (index)}
                <option value={index}>{option}</option>
            {/each}
        </select>
    {/if}
{:else}
    <div class="slider">
        <Slider
            {label}
            value={Number(value)}
            min={Number(setting.min)}
            max={Number(setting.max)}
            {step}
            oninput={set_number}
        />
        <span class="readout glass">
            <Vfd text={Number(value).toFixed(decimals)} width={3} size={12} />
            {#if setting.unit}<small>{setting.unit}</small>{/if}
        </span>
    </div>
{/if}

<style>
    /* Band-select buttons (like FM/AM keys) with an indicator on the active one */
    .segmented {
        display: inline-flex;
        gap: 4px;
    }

    .segmented button {
        display: inline-flex;
        align-items: center;
        gap: 6px;
        height: 26px;
        padding: 0 10px;
        border: 1px solid var(--panel-edge);
        border-radius: 4px;
        background: linear-gradient(180deg, var(--button-top), var(--button-bottom));
        box-shadow: inset 0 1px 0 rgb(255 255 255 / 0.08), 0 1px 2px rgb(0 0 0 / 0.45);
        color: var(--text-secondary);
        font-family: var(--font-label);
        font-size: 11px;
        font-weight: 600;
        letter-spacing: 0.1em;
        text-transform: uppercase;
        cursor: pointer;
    }

    .segmented button::before {
        content: '';
        width: 5px;
        height: 5px;
        border-radius: 50%;
        background: color-mix(in srgb, var(--accent) 18%, #000);
    }

    .segmented button[aria-checked='true'] {
        color: var(--text);
        box-shadow: inset 0 2px 4px rgb(0 0 0 / 0.55);
    }

    .segmented button[aria-checked='true']::before {
        background: var(--accent);
        box-shadow: 0 0 6px var(--accent);
    }

    select.field {
        height: 28px;
        min-width: 140px;
    }

    .slider {
        display: flex;
        align-items: center;
        gap: 10px;
        width: 240px;
    }

    .readout {
        display: inline-flex;
        flex: none;
        align-items: baseline;
        justify-content: flex-end;
        gap: 4px;
        min-width: 64px;
        padding: 5px 7px;
    }

    small {
        color: var(--display-dim);
        font-family: var(--font-display-label);
        font-size: var(--display-label-size);
    }
</style>
