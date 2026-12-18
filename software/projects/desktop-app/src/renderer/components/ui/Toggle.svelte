<script lang="ts">
    let { checked, onchange, disabled = false, label }: {
        checked: boolean;
        onchange: (checked: boolean) => void;
        disabled?: boolean;
        label: string;
    } = $props();
</script>

<!-- Slide switch with an indicator LED -->
<button
    class="toggle"
    role="switch"
    aria-checked={checked}
    aria-label={label}
    {disabled}
    onclick={() => onchange(!checked)}
>
    <span class="led" aria-hidden="true"></span>
    <span class="slot" aria-hidden="true"><span class="thumb"></span></span>
</button>

<style>
    .toggle {
        display: inline-flex;
        flex: none;
        align-items: center;
        gap: 7px;
        padding: 0;
        border: 0;
        background: none;
        cursor: pointer;
    }

    .toggle:disabled {
        opacity: 0.4;
        cursor: not-allowed;
    }

    .led {
        width: 7px;
        height: 7px;
        border-radius: 50%;
        background: #2a1a1a;
        box-shadow: inset 0 -1px 2px rgb(0 0 0 / 0.6);
        transition: background 120ms, box-shadow 120ms;
    }

    [aria-checked='true'] .led {
        background: var(--led-green);
        box-shadow: 0 0 7px var(--led-green);
    }

    .slot {
        position: relative;
        width: 38px;
        height: 18px;
        border: 1px solid var(--glass-edge);
        border-radius: 3px;
        background: var(--glass);
        box-shadow: inset 0 2px 4px rgb(0 0 0 / 0.8), 0 1px 0 rgb(255 255 255 / 0.05);
    }

    /* Ribbed slider cap */
    .thumb {
        position: absolute;
        top: 1px;
        left: 1px;
        width: 18px;
        height: 14px;
        border-radius: 2px;
        background:
            repeating-linear-gradient(90deg, rgb(0 0 0 / 0.35) 0 1px, transparent 1px 3px) center / 9px 8px no-repeat,
            linear-gradient(180deg, var(--control-cap), var(--button-bottom));
        box-shadow: inset 0 1px 0 rgb(255 255 255 / 0.15), 0 1px 2px rgb(0 0 0 / 0.6);
        transition: transform 140ms;
    }

    [aria-checked='true'] .thumb {
        transform: translateX(18px);
    }
</style>
