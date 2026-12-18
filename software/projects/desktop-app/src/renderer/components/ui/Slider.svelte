<script lang="ts">
    let { value, min, max, step, oninput, disabled = false, label }: {
        value: number;
        min: number;
        max: number;
        step: number;
        oninput: (value: number) => void;
        disabled?: boolean;
        label: string;
    } = $props();

    const fill = $derived(max > min ? ((value - min) / (max - min)) * 100 : 0);
</script>

<input
    type="range"
    {min}
    {max}
    {step}
    {value}
    {disabled}
    aria-label={label}
    style:--fill="{fill}%"
    oninput={event => oninput(Number(event.currentTarget.value))}
/>

<style>
    input {
        width: 100%;
        height: 20px;
        margin: 0;
        background: transparent;
        appearance: none;
        cursor: pointer;
    }

    input:disabled {
        opacity: 0.45;
        cursor: not-allowed;
    }

    input::-webkit-slider-runnable-track {
        height: 4px;
        border-radius: 2px;
        background: linear-gradient(90deg, var(--brand-secondary) var(--fill), var(--border-strong) var(--fill));
    }

    input::-webkit-slider-thumb {
        width: 14px;
        height: 14px;
        margin-top: -5px;
        border: 2px solid var(--bg);
        border-radius: 50%;
        background: var(--text);
        appearance: none;
        box-shadow: 0 0 0 1px var(--brand-secondary);
    }
</style>
