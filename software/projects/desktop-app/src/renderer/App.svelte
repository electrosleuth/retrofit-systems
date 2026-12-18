<script lang="ts">
    import Header from './components/Header.svelte';
    import DeviceCard from './components/DeviceCard.svelte';
    import SystemCard from './components/SystemCard.svelte';
    import UtilitiesCard from './components/UtilitiesCard.svelte';
    import AudioMeters from './components/AudioMeters.svelte';
    import EqPanel from './components/EqPanel.svelte';
    import SettingsPanel from './components/SettingsPanel.svelte';
    import Searching from './components/Searching.svelte';
    import Card from './components/ui/Card.svelte';
    import Toasts from './components/ui/Toasts.svelte';
    import { app } from './lib/app-state.svelte';

    const ready = $derived(Boolean(app.state?.device.ready));
</script>

<div class="app">
    <Header />
    <aside>
        <DeviceCard />
        <SystemCard />
        <UtilitiesCard />
    </aside>
    <main>
        {#if ready}
            <div class="audio">
                <Card title="Levels">
                    <AudioMeters />
                </Card>
                <EqPanel />
            </div>
            <SettingsPanel />
        {:else}
            <Searching />
        {/if}
    </main>
</div>
<Toasts />

<style>
    .app {
        display: grid;
        grid-template-columns: 280px 1fr;
        grid-template-rows: auto 1fr;
        min-height: 100%;
    }

    .app > :global(header) {
        grid-column: 1 / -1;
    }

    aside,
    main {
        display: flex;
        flex-direction: column;
        gap: var(--gap);
        min-width: 0;
        min-height: 0;
        padding: var(--gap);
    }

    aside {
        padding-right: 0;
    }

    .audio {
        display: grid;
        grid-template-columns: auto 1fr;
        gap: var(--gap);
        flex: 1 1 auto;
        min-height: 300px;
    }

    .audio > :global(.card) {
        height: 100%;
    }
</style>
