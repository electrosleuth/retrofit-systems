<script lang="ts">
    import Cable from '@lucide/svelte/icons/cable';
    import Check from '@lucide/svelte/icons/check';
    import Chip from '@lucide/svelte/icons/cpu';
    import FolderOpen from '@lucide/svelte/icons/folder-open';
    import Play from '@lucide/svelte/icons/play';
    import RefreshCw from '@lucide/svelte/icons/refresh-cw';
    import TriangleAlert from '@lucide/svelte/icons/triangle-alert';
    import Usb from '@lucide/svelte/icons/usb';
    import { tick } from 'svelte';
    import type {
        Factory_State,
        Preparation_State,
        Preparation_Steps,
        Programmer_State,
        Otp_Write_Result,
        Serial_Fields,
    } from '../shared/types';
    import { error_message, factory } from './lib/bridge';

    let app_state = $state<Factory_State | null>(null);
    let preparation = $state<Preparation_State | null>(null);
    let action_error = $state<string | null>(null);
    let refreshing = $state(false);
    let finalizing = $state(false);
    let otp_write_result = $state<Otp_Write_Result | null>(null);
    let finalization_output = $state('');
    let console_element = $state<HTMLPreElement | null>(null);
    let follow_output = $state(true);
    factory.on_finalization_output(chunk => {
        finalization_output += chunk;
    });

    $effect(() => {
        if (finalization_output && follow_output) {
            void scroll_console_to_end();
        }
    });

    async function scroll_console_to_end() {
        await tick();
        console_element?.scrollTo({ top: console_element.scrollHeight });
    }

    function update_console_follow() {
        if (!console_element) return;
        const distance_from_bottom = console_element.scrollHeight
            - console_element.scrollTop
            - console_element.clientHeight;
        follow_output = distance_from_bottom < 24;
    }

    function resume_following_output() {
        follow_output = true;
        void scroll_console_to_end();
    }

    factory.on_state_changed(next => {
        app_state = next;
    });
    factory.get_state().then(snapshot => {
        app_state ??= snapshot;
    });
    factory.get_preparation().then(snapshot => {
        preparation = snapshot;
    });

    const programmers = $derived(app_state ? [app_state.programmers.barb, app_state.programmers.ric] : []);
    const both_resolved = $derived(programmers.length === 2
        && programmers.every(programmer => programmer.connection === 'resolved'));
    const otp_conflicts = $derived(Boolean(
        preparation?.steps.write_barb_otp
        && app_state?.barb_otp.state === 'ready',
    ));
    const setup_ready = $derived(Boolean(
        app_state?.programmers.barb.connection === 'resolved'
        && (
            app_state?.barb_otp.state === 'virgin'
            || app_state?.barb_otp.state === 'ready'
        )
        && (
            !preparation?.steps.write_barb_otp
            || app_state?.barb_otp.state === 'virgin'
        )
        && preparation?.execution_available
        && !otp_conflicts,
    ));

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

    async function select_product(event: Event) {
        action_error = null;
        try {
            preparation = await factory.select_product((event.currentTarget as HTMLSelectElement).value);
        } catch (error) {
            action_error = error_message(error);
        }
    }

    async function update_serial(key: keyof Serial_Fields, value: string) {
        if (!preparation) return;
        const next_value = key === 'week' || key === 'year' || key === 'sequence'
            ? value.replace(/\D/g, '')
            : value.toUpperCase().replace(/[^A-Z]/g, '').slice(0, 1);
        preparation = {
            ...preparation,
            serial_fields: { ...preparation.serial_fields, [key]: next_value },
        };
        try {
            preparation = await factory.update_serial({ [key]: next_value });
        } catch (error) {
            action_error = error_message(error);
        }
    }

    async function choose_package() {
        action_error = null;
        try {
            const selected = await factory.choose_firmware_package();
            if (selected) preparation = selected;
        } catch (error) {
            action_error = error_message(error);
        }
    }

    async function update_step(key: keyof Preparation_Steps, checked: boolean) {
        if (!preparation) return;
        preparation = {
            ...preparation,
            steps: { ...preparation.steps, [key]: checked },
        };
        try {
            preparation = await factory.update_steps({ [key]: checked });
        } catch (error) {
            action_error = error_message(error);
        }
    }

    async function start_finalization() {
        if (!setup_ready || finalizing) return;
        finalizing = true;
        action_error = null;
        otp_write_result = null;
        finalization_output = '';
        follow_output = true;
        try {
            const result = await factory.start_finalization();
            if (result) {
                otp_write_result = result;
                preparation = result.preparation;
            }
        } catch (error) {
            action_error = error_message(error);
        } finally {
            finalizing = false;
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
            <li><span>01</span><div><strong>Connect</strong><small>Resolve programmers</small></div><Check size={15} /></li>
            <li class="active"><span>02</span><div><strong>Prepare</strong><small>Identity and firmware</small></div></li>
            <li><span>03</span><div><strong>Program</strong><small>BARB and RIC</small></div></li>
            <li><span>04</span><div><strong>Validate</strong><small>Factory self-test</small></div></li>
        </ol>
        <div class="scope-note">
            <div class="label">Current scope</div>
            <p>Configure identity and select firmware assets. Programming remains disabled until its pipeline is implemented and validated.</p>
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
        {#if otp_write_result}
            <div class={otp_write_result.verified ? 'success-banner' : 'warning-banner'} role="status">
                {#if otp_write_result.verified}
                    <Check size={16} />
                    {#if otp_write_result.wrote_otp}
                        Wrote and verified BARB OTP: {otp_write_result.serial} / product ID {otp_write_result.product_id}.
                    {/if}
                    {#if otp_write_result.programmed_barb}
                        BARB firmware programming completed.
                    {/if}
                {:else}
                    <TriangleAlert size={16} />
                    OTP write command succeeded, but verification needs attention: {otp_write_result.warning}
                {/if}
            </div>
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

        <section class="panel preparation">
            <div class="section-heading">
                <div>
                    <div class="label">Finalization setup</div>
                    <h2>New unit configuration</h2>
                </div>
                <span class={`readiness ${setup_ready ? 'ready' : ''}`}>
                    <span class="led"></span>
                    {setup_ready ? 'Setup ready' : 'Setup incomplete'}
                </span>
            </div>

            {#if preparation}
                <div class="preparation-grid">
                    <div class="identity-form">
                        <label class="form-field product-field">
                            <span class="label">Product</span>
                            <select class="field" value={preparation.selected_product.id} onchange={select_product}>
                                {#each preparation.products as product (product.id)}
                                    <option value={product.id}>{product.name} / {product.model} / ID {product.product_id}</option>
                                {/each}
                            </select>
                        </label>

                        <div class="serial-fields">
                            <label class="form-field">
                                <span class="label">HW variant</span>
                                <input class="field" maxlength="1" value={preparation.serial_fields.hw_variant} oninput={event => update_serial('hw_variant', event.currentTarget.value)} />
                                {#if preparation.field_errors.hw_variant}<small>{preparation.field_errors.hw_variant}</small>{/if}
                            </label>
                            <label class="form-field">
                                <span class="label">HW revision</span>
                                <input class="field" maxlength="1" value={preparation.serial_fields.hw_revision} oninput={event => update_serial('hw_revision', event.currentTarget.value)} />
                                {#if preparation.field_errors.hw_revision}<small>{preparation.field_errors.hw_revision}</small>{/if}
                            </label>
                            <label class="form-field">
                                <span class="label">CM ID</span>
                                <input class="field" maxlength="1" value={preparation.serial_fields.cm_id} oninput={event => update_serial('cm_id', event.currentTarget.value)} />
                                {#if preparation.field_errors.cm_id}<small>{preparation.field_errors.cm_id}</small>{/if}
                            </label>
                            <label class="form-field">
                                <span class="label">Week</span>
                                <input class="field" maxlength="2" inputmode="numeric" value={preparation.serial_fields.week} oninput={event => update_serial('week', event.currentTarget.value)} />
                                {#if preparation.field_errors.week}<small>{preparation.field_errors.week}</small>{/if}
                            </label>
                            <label class="form-field">
                                <span class="label">Year</span>
                                <input class="field" maxlength="2" inputmode="numeric" value={preparation.serial_fields.year} oninput={event => update_serial('year', event.currentTarget.value)} />
                                {#if preparation.field_errors.year}<small>{preparation.field_errors.year}</small>{/if}
                            </label>
                            <label class="form-field">
                                <span class="label">Sequence</span>
                                <input class="field" maxlength="4" inputmode="numeric" value={preparation.serial_fields.sequence} oninput={event => update_serial('sequence', event.currentTarget.value)} />
                                {#if preparation.field_errors.sequence}<small>{preparation.field_errors.sequence}</small>{/if}
                            </label>
                        </div>

                        <div class="serial-preview glass">
                            <span class="label">Serial preview</span>
                            <strong>{preparation.serial_preview ?? 'INCOMPLETE'}</strong>
                        </div>
                    </div>

                    <div class="package-config">
                        <div class="subheading">
                            <span class="label">Firmware package</span>
                            <button class="btn" onclick={choose_package}><FolderOpen size={15} />Choose folder</button>
                        </div>
                        <div class={`package-card glass ${preparation.firmware_package?.valid ? 'valid' : ''}`}>
                            {#if preparation.firmware_package}
                                <strong>{preparation.firmware_package.name}</strong>
                                <code>{preparation.firmware_package.path}</code>
                                <div class="package-versions">
                                    <span>RIC <b>{preparation.firmware_package.ric.version ?? 'missing'}</b></span>
                                    <span>BARB <b>{preparation.firmware_package.barb.version ?? 'missing'}</b></span>
                                </div>
                                {#each preparation.firmware_package.errors as package_error}
                                    <small><TriangleAlert size={13} />{package_error}</small>
                                {/each}
                            {:else}
                                <strong>No firmware package selected</strong>
                                <p>Choose the top-level <code>rs1_fw_...</code> directory containing <code>ric</code> and <code>barb</code>.</p>
                            {/if}
                        </div>

                        <div class="steps">
                            <span class="label">Operations to include</span>
                            <label><input type="checkbox" checked={preparation.steps.write_barb_otp} onchange={event => update_step('write_barb_otp', event.currentTarget.checked)} /><span><b>Write BARB OTP</b><small>Burn the prepared product ID and serial</small></span></label>
                            <label><input type="checkbox" checked={preparation.steps.program_barb} onchange={event => update_step('program_barb', event.currentTarget.checked)} /><span><b>Program BARB</b><small>Flash bootloader, partitions, OTA data, and app</small></span></label>
                            <label><input type="checkbox" disabled checked={preparation.steps.program_ric} /><span><b>Program RIC</b><small>Not implemented in this milestone</small></span></label>
                            <label><input type="checkbox" disabled checked={preparation.steps.execute_tests} /><span><b>Execute tests</b><small>Not implemented in this milestone</small></span></label>
                        </div>
                    </div>
                </div>

                {#if otp_conflicts}
                    <div class="warning-banner"><TriangleAlert size={16} />BARB already has an OTP identity. Disable “Write BARB OTP” or use a different DUT before finalization.</div>
                {/if}

                <div class="launch-row">
                    <div>
                        <strong>{setup_ready ? 'Selected BARB operations are ready to run.' : 'Complete the required BARB operation preconditions.'}</strong>
                        <small>{preparation.execution_message}</small>
                    </div>
                    <button class="btn primary launch" disabled={!setup_ready || finalizing} title={preparation.execution_message} onclick={start_finalization}>
                        <Play size={15} />{finalizing ? 'Running…' : 'Start selected operations'}
                    </button>
                </div>
                <div class="database-note">
                    <span class="label">Local factory database</span>
                    <code>{preparation.database_path}</code>
                    <span>Defaults and finalized-unit history stay outside the repository.</span>
                </div>
            {/if}
        </section>

        <section class="panel output-panel">
            <div class="section-heading">
                <div>
                    <div class="label">BARB programming output</div>
                    <h2>Command console</h2>
                </div>
                <div class="console-status">
                    {#if !follow_output}
                        <button class="follow-button" onclick={resume_following_output}>Follow latest output</button>
                    {/if}
                    {#if finalizing}<span class="running-label"><span class="led online"></span>Running</span>{/if}
                </div>
            </div>
            <pre bind:this={console_element} onscroll={update_console_follow}>{finalization_output || 'BARB programming output will appear here.'}</pre>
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

    .preparation { margin-top: 16px; padding: 20px; }
    .section-heading, .subheading, .readiness, .launch-row {
        display: flex;
        align-items: center;
        justify-content: space-between;
    }
    .readiness {
        gap: 8px;
        color: var(--text-muted);
        font-family: var(--font-label);
        font-size: 12px;
        font-weight: 600;
        letter-spacing: 0.08em;
        text-transform: uppercase;
    }
    .readiness.ready { color: var(--ok); }
    .readiness.ready .led { background: var(--ok); box-shadow: 0 0 8px var(--ok); }
    .preparation-grid { display: grid; grid-template-columns: minmax(0, 1.1fr) minmax(350px, 0.9fr); gap: 24px; margin-top: 20px; }
    .identity-form, .package-config { min-width: 0; }
    .form-field { display: flex; flex-direction: column; gap: 7px; min-width: 0; }
    .form-field small { color: var(--danger); font-size: 11px; line-height: 1.3; }
    .product-field { max-width: 350px; }
    .serial-fields { display: grid; grid-template-columns: repeat(6, minmax(70px, 1fr)); gap: 10px; margin-top: 16px; }
    .serial-fields .field { width: 100%; text-align: center; text-transform: uppercase; }
    .serial-preview { display: flex; flex-direction: column; gap: 7px; margin-top: 16px; padding: 13px 16px; }
    .serial-preview strong { color: var(--display); font-family: ui-monospace, SFMono-Regular, Consolas, monospace; font-size: 25px; letter-spacing: 0.055em; overflow-wrap: anywhere; }
    .subheading { gap: 14px; }
    .package-card { margin-top: 10px; padding: 14px; }
    .package-card.valid { border-color: color-mix(in srgb, var(--ok) 35%, var(--glass-edge)); }
    .package-card > strong, .package-card > code { display: block; }
    .package-card > code { margin-top: 4px; color: var(--text-muted); font-size: 11px; overflow-wrap: anywhere; }
    .package-card p { margin: 7px 0 0; color: var(--text-muted); }
    .package-card > small { display: flex; align-items: center; gap: 5px; margin-top: 7px; color: var(--danger); }
    .package-versions { display: flex; gap: 18px; margin-top: 13px; color: var(--text-muted); }
    .package-versions b { color: var(--text-secondary); font-family: ui-monospace, SFMono-Regular, Consolas, monospace; }
    .steps { display: flex; flex-direction: column; gap: 8px; margin-top: 18px; }
    .steps > label { display: flex; align-items: flex-start; gap: 9px; padding: 8px 10px; border: 1px solid var(--border); border-radius: var(--radius-sm); background: rgb(0 0 0 / 0.1); }
    .steps input { margin-top: 3px; accent-color: var(--accent); }
    .steps b, .steps small { display: block; }
    .steps b { color: var(--text-secondary); font-weight: 500; }
    .steps small { margin-top: 2px; color: var(--text-muted); }
    .warning-banner { display: flex; align-items: center; gap: 8px; margin-top: 18px; padding: 11px 13px; border: 1px solid color-mix(in srgb, #ffad33 45%, transparent); border-radius: var(--radius-sm); background: rgb(255 173 51 / 0.07); color: #ffd18a; }
    .success-banner { display: flex; align-items: center; gap: 8px; margin-bottom: 14px; padding: 11px 13px; border: 1px solid color-mix(in srgb, var(--ok) 45%, transparent); border-radius: var(--radius-sm); background: rgb(0 204 102 / 0.07); color: #9cf0bf; }
    .launch-row { gap: 20px; margin-top: 18px; padding-top: 17px; border-top: 1px solid var(--border); }
    .launch-row strong, .launch-row small { display: block; }
    .launch-row small { margin-top: 4px; color: var(--text-muted); }
    .launch { min-width: 170px; }
    .database-note { display: grid; grid-template-columns: auto minmax(0, 1fr); gap: 5px 12px; margin-top: 15px; color: var(--text-muted); font-size: 11px; }
    .database-note code { overflow-wrap: anywhere; }
    .database-note > span:last-child { grid-column: 1 / -1; }
    .output-panel { margin-top: 16px; padding: 20px; }
    .output-panel pre {
        min-height: 150px;
        max-height: 320px;
        margin: 16px 0 0;
        padding: 14px;
        overflow: auto;
        border: 1px solid var(--glass-edge);
        border-radius: var(--radius-sm);
        background: #030606;
        color: #9cd9b5;
        font-family: ui-monospace, SFMono-Regular, Consolas, monospace;
        font-size: 12px;
        line-height: 1.45;
        white-space: pre-wrap;
        user-select: text;
    }
    .running-label { display: flex; align-items: center; gap: 8px; color: var(--ok); font-family: var(--font-label); font-size: 12px; font-weight: 600; letter-spacing: 0.08em; text-transform: uppercase; }
    .console-status { display: flex; align-items: center; gap: 12px; }
    .follow-button {
        padding: 4px 9px;
        border: 1px solid var(--border);
        border-radius: var(--radius-sm);
        background: var(--surface-raised);
        color: var(--text-secondary);
        font-family: var(--font-label);
        font-size: 11px;
        font-weight: 600;
        letter-spacing: 0.06em;
        text-transform: uppercase;
        cursor: pointer;
    }
    .follow-button:hover { color: var(--text); border-color: var(--accent); }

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
        .preparation-grid { grid-template-columns: 1fr; }
    }
</style>
