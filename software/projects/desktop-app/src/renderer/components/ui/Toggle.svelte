<script lang="ts">
    let { checked, onchange, disabled = false, label }: {
        checked: boolean;
        onchange: (checked: boolean) => void;
        disabled?: boolean;
        label: string;
    } = $props();
</script>

<button
    class="toggle"
    role="switch"
    aria-checked={checked}
    aria-label={label}
    {disabled}
    onclick={() => onchange(!checked)}
>
    <span class="thumb"></span>
</button>

<style>
    .toggle {
        position: relative;
        flex: none;
        width: 36px;
        height: 20px;
        padding: 0;
        border: 1px solid var(--border-strong);
        border-radius: 10px;
        background: var(--bg);
        cursor: pointer;
        transition: background 150ms, border-color 150ms;
    }

    .toggle[aria-checked='true'] {
        border-color: transparent;
        background: var(--brand-primary);
    }

    .toggle:disabled {
        opacity: 0.45;
        cursor: not-allowed;
    }

    .thumb {
        position: absolute;
        top: 2px;
        left: 2px;
        width: 14px;
        height: 14px;
        border-radius: 50%;
        background: var(--text-secondary);
        transition: transform 150ms, background 150ms;
    }

    .toggle[aria-checked='true'] .thumb {
        background: #0b1a12;
        transform: translateX(16px);
    }
</style>
