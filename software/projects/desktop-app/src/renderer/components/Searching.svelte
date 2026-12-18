<script lang="ts">
    import { app } from '../lib/app-state.svelte';

    const MESSAGES = {
        'adapter-off': ['Bluetooth is off', 'Turn on Bluetooth on this computer to find your RS-1.'],
        scanning: ['Searching for RS-1', 'Make sure the device is powered and nearby.'],
        connecting: ['Connecting', 'Found an RS-1. Connecting…'],
        initializing: ['Loading device', 'Reading device info and settings…'],
        connected: ['Loading device', 'Reading device info and settings…'],
    } as const;

    const message = $derived(MESSAGES[app.state?.connection ?? 'scanning']);
    const off = $derived(app.state?.connection === 'adapter-off');
</script>

<div class="searching" class:off>
    <div class="radar" aria-hidden="true">
        <span></span><span></span><span></span>
        <div class="core"></div>
    </div>
    <h2>{message[0]}</h2>
    <p>{message[1]}</p>
</div>

<style>
    .searching {
        display: flex;
        flex-direction: column;
        align-items: center;
        justify-content: center;
        gap: 6px;
        height: 100%;
        color: var(--text-muted);
    }

    h2 {
        margin: 16px 0 0;
        color: var(--text);
        font-size: 18px;
        font-weight: 600;
    }

    p {
        margin: 0;
    }

    .radar {
        position: relative;
        width: 120px;
        height: 120px;
    }

    .radar span {
        position: absolute;
        inset: 0;
        border: 2px solid var(--brand-secondary);
        border-radius: 50%;
        opacity: 0;
        animation: ping 2.4s ease-out infinite;
    }

    .radar span:nth-child(2) { animation-delay: 0.8s; }
    .radar span:nth-child(3) { animation-delay: 1.6s; }

    .core {
        position: absolute;
        inset: 46px;
        border-radius: 50%;
        background: var(--brand-primary);
        box-shadow: 0 0 24px var(--brand-primary);
    }

    .off .radar span {
        animation: none;
    }

    .off .core {
        background: var(--text-muted);
        box-shadow: none;
    }

    @keyframes ping {
        from { opacity: 0.8; transform: scale(0.3); }
        to { opacity: 0; transform: scale(1); }
    }
</style>
