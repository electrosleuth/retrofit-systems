<script lang="ts">
    import Card from './ui/Card.svelte';
    import InfoTip from './ui/InfoTip.svelte';
    import SettingControl from './SettingControl.svelte';
    import { app } from '../lib/app-state.svelte';
    import { SETTING_DESCRIPTIONS, SETTING_DISPLAY_NAMES } from '../lib/setting-text';

    // EQ keys have their own panel.
    const is_eq = (key: string) => key.startsWith('aud.eq.');

    const settings = $derived(app.state?.device.settings ?? null);
    const groups = $derived.by(() => {
        const entries = Object.entries(settings ?? {}).filter(([key]) => !is_eq(key));
        return [
            { title: 'General', items: entries.filter(([key]) => !key.startsWith('aud.')) },
            { title: 'Audio', items: entries.filter(([key]) => key.startsWith('aud.')) },
        ].filter(group => group.items.length);
    });
</script>

<Card title="Settings">
    {#if groups.length}
        <div class="groups">
            {#each groups as group (group.title)}
                <div class="group">
                    {#if groups.length > 1}<h3 class="label">{group.title}</h3>{/if}
                    {#each group.items as [key, setting] (key)}
                        {@const name = SETTING_DISPLAY_NAMES[key] ?? setting.name}
                        <div class="row">
                            <span class="name">
                                {name}
                                {#if SETTING_DESCRIPTIONS[key]}<InfoTip text={SETTING_DESCRIPTIONS[key]} />{/if}
                            </span>
                            <SettingControl {key} {setting} label={name} />
                        </div>
                    {/each}
                </div>
            {/each}
        </div>
    {:else}
        <p class="empty">{settings ? 'No additional settings for this device.' : 'Settings appear once the device is connected.'}</p>
    {/if}
</Card>

<style>
    .groups {
        display: grid;
        grid-template-columns: repeat(auto-fit, minmax(320px, 1fr));
        gap: 4px 24px;
    }

    .group {
        display: flex;
        flex-direction: column;
    }

    h3 {
        margin: 4px 0;
    }

    /* Engraved divider between rows */
    .row {
        display: flex;
        align-items: center;
        justify-content: space-between;
        gap: 16px;
        min-height: 42px;
        border-bottom: 1px solid rgb(0 0 0 / 0.45);
        box-shadow: 0 1px 0 rgb(255 255 255 / 0.035);
    }

    .row:last-child {
        border-bottom: 0;
        box-shadow: none;
    }

    .name {
        display: inline-flex;
        align-items: center;
        gap: 6px;
        color: var(--text);
        font-weight: 500;
    }

    .empty {
        margin: 0;
        color: var(--text-muted);
    }
</style>
