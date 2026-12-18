<script lang="ts">
    import Toggle from './ui/Toggle.svelte';
    import Slider from './ui/Slider.svelte';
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
        <span class="readout num">{Number(value).toFixed(decimals)}{#if setting.unit}<small> {setting.unit}</small>{/if}</span>
    </div>
{/if}

<style>
    .segmented {
        display: inline-flex;
        padding: 2px;
        border: 1px solid var(--border-strong);
        border-radius: var(--radius-sm);
        background: var(--bg);
    }

    .segmented button {
        height: 24px;
        padding: 0 10px;
        border: 0;
        border-radius: 4px;
        background: none;
        color: var(--text-secondary);
        font-size: 12px;
        font-weight: 600;
        cursor: pointer;
    }

    .segmented button[aria-checked='true'] {
        background: var(--brand-secondary);
        color: #0d1a1d;
    }

    select.field {
        height: 28px;
        min-width: 140px;
    }

    .slider {
        display: flex;
        align-items: center;
        gap: 10px;
        width: 220px;
    }

    .readout {
        flex: none;
        min-width: 56px;
        font-weight: 600;
        text-align: right;
    }

    small {
        color: var(--text-muted);
    }
</style>
