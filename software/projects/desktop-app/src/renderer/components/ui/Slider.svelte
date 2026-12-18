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

<!-- Mixing-desk fader: recessed slot, ribbed cap -->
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
        height: 22px;
        margin: 0;
        background: transparent;
        appearance: none;
        cursor: pointer;
    }

    input:disabled {
        opacity: 0.4;
        cursor: not-allowed;
    }

    input::-webkit-slider-runnable-track {
        height: 6px;
        border: 1px solid var(--glass-edge);
        border-radius: 2px;
        background:
            linear-gradient(90deg, var(--display-dim) var(--fill), transparent var(--fill)),
            var(--glass);
        box-shadow: inset 0 1px 3px rgb(0 0 0 / 0.8), 0 1px 0 rgb(255 255 255 / 0.05);
    }

    input::-webkit-slider-thumb {
        width: 12px;
        height: 20px;
        margin-top: -8px;
        border-radius: 2px;
        background:
            linear-gradient(90deg, transparent 5px, var(--accent) 5px 7px, transparent 7px),
            repeating-linear-gradient(0deg, rgb(0 0 0 / 0.3) 0 1px, transparent 1px 3px),
            linear-gradient(180deg, var(--control-cap), var(--button-bottom));
        appearance: none;
        box-shadow: inset 0 1px 0 rgb(255 255 255 / 0.15), 0 1px 3px rgb(0 0 0 / 0.7);
    }
</style>
