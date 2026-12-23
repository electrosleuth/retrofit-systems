<script lang="ts">
    import Cable from '@lucide/svelte/icons/cable';
    import Check from '@lucide/svelte/icons/check';
    import Chip from '@lucide/svelte/icons/cpu';
    import RefreshCw from '@lucide/svelte/icons/refresh-cw';
    import Usb from '@lucide/svelte/icons/usb';
    import type { Factory_State, Programmer_State } from '../shared/types';
    import { error_message, factory } from './lib/bridge';

    let app_state = $state<Factory_State | null>(null);
    let action_error = $state<string | null>(null);
    let refreshing = $state(false);

    factory.on_state_changed(next => {
        app_state = next;
    });
    factory.get_state().then(snapshot => {
        app_state ??= snapshot;
    });

    const programmers = $derived(app_state ? [app_state.programmers.barb, app_state.programmers.ric] : []);
    const both_resolved = $derived(programmers.length === 2
        && programmers.every(programmer => programmer.connection === 'resolved'));

    async function refresh() {
        refreshing = true;
        action_error = null;
        try {
            app_state = await factory.refresh();
        } catch (error) {
            action_error = error_message(error);
        } finally {
            refreshing = false;
        }
    }

    async function read_otp() {
        action_error = null;
        try {
            app_state = await factory.read_barb_otp();
        } catch (error) {
            action_error = error_message(error);
        }
    }

    function connection_label(programmer: Programmer_State) {
        if (programmer.connection === 'resolved') return programmer.selected_port;
        if (programmer.connection === 'detected') return 'USB device detected';
        return 'Not connected';
    }
</script>

<div class="shell">
    <header>
        <div class="brand">
            <div class="brand-mark"><Chip size={19} /></div>
            <div>
                <div class="wordmark">ELECTROSLEUTH</div>
                <div class="product-name label">RS-1 Factory Console</div>
            </div>
        </div>
        <div class="header-status glass">
            <span class={`led ${both_resolved ? 'online' : ''}`}></span>
            <span>{both_resolved ? 'Programmers ready' : 'Waiting for programmers'}</span>
        </div>
    </header>

    <aside>
        <div class="aside-title label">Factory workflow</div>
        <ol>
            <li class="active"><span>01</span><div><strong>Connect</strong><small>Resolve programmers</small></div><Check size={15} /></li>
            <li><span>02</span><div><strong>Identity</strong><small>BARB OTP values</small></div></li>
            <li><span>03</span><div><strong>Program</strong><small>BARB and RIC</small></div></li>
            <li><span>04</span><div><strong>Validate</strong><small>Factory self-test</small></div></li>
        </ol>
        <div class="scope-note">
            <div class="label">Current scope</div>
            <p>Detection, port resolution, and BARB OTP inspection only. Programming actions will be added after this workflow is validated.</p>
        </div>
    </aside>

    <main>
        <section class="page-heading">
            <div>
                <div class="eyebrow label">Station 01 / Connection</div>
                <h1>Hardware overview</h1>
                <p>Connect the factory programmers to resolve their serial ports and inspect the BARB identity stored in OTP.</p>
            </div>
            <button class="btn" disabled={refreshing} onclick={refresh}>
                <RefreshCw size={15} class={refreshing ? 'spin' : ''} />
                {refreshing ? 'Scanning' : 'Refresh'}
            </button>
        </section>

        {#if action_error || app_state?.discovery_error}
            <div class="error-banner" role="alert">{action_error || app_state?.discovery_error}</div>
        {/if}

        <section class="programmer-grid">
            {#each programmers as programmer (programmer.id)}
                <article class="panel programmer">
                    <div class="panel-heading">
                        <div class={`icon-box ${programmer.id === 'barb' ? 'barb' : ''}`}>
                            {#if programmer.id === 'barb'}<Cable size={20} />{:else}<Usb size={20} />{/if}
                        </div>
                        <div>
                            <div class="label">{programmer.id === 'barb' ? 'ESP32 UART' : 'RP2040 SWD + UART'}</div>
                            <h2>{programmer.name}</h2>
                        </div>
                        <span class={`led ${programmer.connection === 'resolved' ? 'online' : ''}`}></span>
                    </div>
                    <div class="connection-value glass">
                        <span class="label">Resolved port</span>
                        <strong>{connection_label(programmer)}</strong>
                    </div>
                    <dl>
                        <div><dt>USB ID</dt><dd class="mono">{programmer.usb_id}</dd></div>
                        <div><dt>Serial number</dt><dd class="mono">{programmer.serial_number ?? '—'}</dd></div>
                        <div><dt>Matching ports</dt><dd>{programmer.candidate_ports.length}</dd></div>
                    </dl>
                </article>
            {/each}
        </section>

        <section class="panel identity">
            <div class="identity-heading">
                <div>
                    <div class="label">BARB / eFuse BLOCK3</div>
                    <h2>Current OTP identity</h2>
                </div>
                <button class="btn primary" disabled={!app_state?.programmers.barb.selected_port || app_state?.barb_otp.state === 'reading'} onclick={read_otp}>
                    <RefreshCw size={15} class={app_state?.barb_otp.state === 'reading' ? 'spin' : ''} />
                    {app_state?.barb_otp.state === 'reading' ? 'Reading OTP' : 'Read again'}
                </button>
            </div>

            <div class="identity-readouts">
                <div class="readout glass">
                    <span class="label">Product ID</span>
                    <strong>{app_state?.barb_otp.product_id ?? '—'}</strong>
                </div>
                <div class="readout glass serial">
                    <span class="label">Serial number</span>
                    <strong>{app_state?.barb_otp.serial ?? '—'}</strong>
                </div>
                <div class={`otp-status ${app_state?.barb_otp.state === 'ready' || app_state?.barb_otp.state === 'virgin' ? 'ready' : ''}`}>
                    <span class="label">OTP status</span>
                    <strong>
                        {#if app_state?.barb_otp.state === 'virgin'}Virgin / empty
                        {:else if app_state?.barb_otp.state === 'ready'}Identity present
                        {:else if app_state?.barb_otp.state === 'reading'}Reading
                        {:else if app_state?.barb_otp.state === 'error'}Read failed
                        {:else}Waiting for BARB programmer{/if}
                    </strong>
                    {#if app_state?.barb_otp.error}<small>{app_state.barb_otp.error}</small>{/if}
                </div>
            </div>
        </section>
    </main>
</div>

<style>
    .shell {
        display: grid;
        grid-template-columns: 235px 1fr;
        grid-template-rows: 60px 1fr;
        min-height: 100%;
    }

    header {
        grid-column: 1 / -1;
        display: flex;
        align-items: center;
        justify-content: space-between;
        padding: 0 20px;
        border-bottom: 1px solid var(--panel-edge);
        background: linear-gradient(180deg, var(--panel-top), var(--panel-bottom));
        box-shadow: 0 5px 18px rgb(0 0 0 / 0.35);
    }

    .brand, .header-status, .panel-heading, .identity-heading, .page-heading {
        display: flex;
        align-items: center;
    }

    .brand { gap: 11px; }
    .brand-mark {
        display: grid;
        place-items: center;
        width: 34px;
        height: 34px;
        border-radius: 7px;
        background: linear-gradient(135deg, var(--brand-primary), var(--brand-secondary));
        color: #02150c;
        box-shadow: inset 0 1px 0 rgb(255 255 255 / 0.35), 0 2px 5px rgb(0 0 0 / 0.4);
    }
    .wordmark { font-size: 17px; font-weight: 700; letter-spacing: 0.15em; }
    .product-name { margin-top: 2px; }

    .header-status {
        gap: 9px;
        min-width: 185px;
        height: 32px;
        padding: 0 12px;
        color: var(--display);
        font-family: var(--font-label);
        letter-spacing: 0.08em;
        text-transform: uppercase;
    }

    aside {
        display: flex;
        flex-direction: column;
        padding: 24px 14px 18px;
        border-right: 1px solid var(--panel-edge);
        background: rgb(0 0 0 / 0.13);
    }
    .aside-title { padding: 0 9px 12px; }
    ol { display: flex; flex-direction: column; gap: 5px; margin: 0; padding: 0; list-style: none; }
    li {
        display: grid;
        grid-template-columns: 29px 1fr 16px;
        gap: 9px;
        align-items: center;
        min-height: 55px;
        padding: 8px 10px;
        border: 1px solid transparent;
        border-radius: var(--radius);
        color: var(--text-muted);
    }
    li.active {
        border-color: var(--border);
        background: var(--surface-raised);
        color: var(--text);
        box-shadow: inset 3px 0 0 var(--accent);
    }
    li > span { color: var(--display); font-family: var(--font-label); font-size: 12px; font-weight: 600; }
    li strong, li small { display: block; }
    li strong { font-size: 14px; }
    li small { margin-top: 2px; font-size: 11px; color: var(--text-muted); }
    li :global(svg) { color: var(--ok); }
    .scope-note { margin-top: auto; padding: 14px 10px 0; border-top: 1px solid var(--border); }
    .scope-note p { margin: 7px 0 0; color: var(--text-muted); font-size: 12px; line-height: 1.55; }

    main { min-width: 0; padding: 28px 32px 32px; overflow: auto; }
    .page-heading { justify-content: space-between; margin-bottom: 23px; gap: 24px; }
    .page-heading p { max-width: 700px; margin: 7px 0 0; color: var(--text-secondary); font-size: 14px; }
    h1, h2 { margin: 0; font-weight: 600; }
    h1 { margin-top: 5px; font-size: 30px; letter-spacing: -0.02em; }
    h2 { margin-top: 2px; font-size: 19px; }
    .eyebrow { color: var(--accent); }

    .programmer-grid { display: grid; grid-template-columns: repeat(2, minmax(0, 1fr)); gap: 16px; }
    .programmer { padding: 18px; }
    .panel {
        border: 1px solid var(--panel-edge);
        border-radius: var(--radius);
        background: var(--panel-texture), linear-gradient(180deg, var(--panel-top), var(--panel-bottom));
        box-shadow: inset 0 1px 0 var(--panel-highlight), 0 8px 24px rgb(0 0 0 / 0.22);
    }
    .panel-heading { gap: 11px; }
    .panel-heading > :global(.led) { margin-left: auto; }
    .icon-box {
        display: grid;
        place-items: center;
        width: 38px;
        height: 38px;
        border: 1px solid var(--border);
        border-radius: 7px;
        background: var(--surface-raised);
        color: var(--brand-secondary);
    }
    .icon-box.barb { color: var(--brand-primary); }
    .connection-value { display: flex; flex-direction: column; gap: 5px; margin-top: 17px; padding: 12px 14px; }
    .connection-value strong { color: var(--display); font-family: ui-monospace, SFMono-Regular, Consolas, monospace; font-size: 17px; font-weight: 600; overflow-wrap: anywhere; }
    dl { margin: 12px 0 0; }
    dl div { display: flex; justify-content: space-between; gap: 20px; padding: 7px 2px; border-bottom: 1px solid var(--border); }
    dl div:last-child { border-bottom: 0; }
    dt { color: var(--text-muted); }
    dd { margin: 0; color: var(--text-secondary); text-align: right; }
    .mono { font-family: ui-monospace, SFMono-Regular, Consolas, monospace; }

    .identity { margin-top: 16px; padding: 20px; }
    .identity-heading { justify-content: space-between; }
    .identity-readouts { display: grid; grid-template-columns: minmax(160px, 0.6fr) minmax(290px, 1.4fr) minmax(220px, 0.8fr); gap: 12px; margin-top: 18px; }
    .readout { display: flex; flex-direction: column; justify-content: center; min-height: 91px; padding: 14px 16px; }
    .readout strong { margin-top: 8px; color: var(--display); font-family: ui-monospace, SFMono-Regular, Consolas, monospace; font-size: 24px; letter-spacing: 0.04em; }
    .readout.serial strong { font-size: 27px; }
    .otp-status { display: flex; flex-direction: column; justify-content: center; padding: 10px 16px; border-left: 1px solid var(--border); }
    .otp-status strong { margin-top: 8px; color: var(--text-secondary); }
    .otp-status.ready strong { color: var(--ok); }
    .otp-status small { margin-top: 6px; color: var(--danger); line-height: 1.35; }

    .led {
        display: inline-block;
        width: 8px;
        height: 8px;
        flex: 0 0 8px;
        border-radius: 50%;
        background: var(--text-muted);
        box-shadow: 0 0 7px color-mix(in srgb, var(--text-muted) 55%, transparent);
    }
    .led.online { background: var(--ok); box-shadow: 0 0 8px var(--ok); }
    .error-banner { margin-bottom: 14px; padding: 11px 13px; border: 1px solid color-mix(in srgb, var(--danger) 55%, transparent); border-radius: var(--radius-sm); background: color-mix(in srgb, var(--danger) 9%, var(--panel-bottom)); color: #ffaaa7; }

    :global(.spin) { animation: spin 0.8s linear infinite; }
    @keyframes spin { to { transform: rotate(360deg); } }

    @media (max-width: 1150px) {
        .identity-readouts { grid-template-columns: 1fr 1.5fr; }
        .otp-status { grid-column: 1 / -1; border-left: 0; border-top: 1px solid var(--border); }
    }
</style>
