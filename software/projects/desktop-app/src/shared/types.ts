// Types shared by the main process (via JSDoc `import('../shared/types')`) and the renderer.
// Type declarations only: this file is never executed.

export type Connection_State = 'adapter-off' | 'scanning' | 'connecting' | 'initializing' | 'connected';

/** device.getInfo result. */
export interface Device_Info {
    model: string;
    serial: string;
    compat: string;
    fwversion: string;
    rcuFwVer?: string;
    hostId?: number;
    hostName?: string;
    crashTot?: number;
    crashNew?: number;
    lifetc?: number;
    [key: string]: unknown;
}

/** One entry of settings.getAll "settings". */
export interface Setting {
    name: string;
    type: 'bool' | 'int' | 'float';
    value: boolean | number;
    min?: number | boolean;
    max?: number | boolean;
    step?: number | boolean;
    unit?: string;
    numdec?: number;
    enums?: string[];
}

/** One entry of status.getAll "status": `tp` is 'i' (int), 'f' (float), or 's' (string). */
export interface Status_Value {
    tp: 'i' | 'f' | 's';
    val: number | string;
}

export type Host_Entry = [id: number, name: string];

export interface Device_Section {
    /** Startup exchange finished; everything below is populated. */
    ready: boolean;
    info: Device_Info | null;
    settings: Record<string, Setting> | null;
    status_attributes: Record<string, { name: string }> | null;
    status: Record<string, Status_Value> | null;
    supported_hosts: Host_Entry[] | null;
}

export interface Firmware_Section {
    stage: 'idle' | 'preparing' | 'updating' | 'rebooting' | 'complete';
    rcu_stage: 'idle' | 'preparing' | 'download' | 'installStart' | 'bootloader' | 'installWriting' | 'finalizing' | 'done';
    /** 0–100 for the current step. */
    progress: number;
}

export interface Host_Change_Section {
    /** 'rebooting': the device restarts to apply the new host; 'done' after it reconnects. */
    stage: 'idle' | 'changing' | 'rebooting' | 'done';
}

export interface Diagnostics_Section {
    stage: 'idle' | 'summary' | 'collecting' | 'customerInfo' | 'compressing' | 'saving' | 'complete';
    description: string;
    progress: number;
}

export interface Factory_Reset_Section {
    stage: 'idle' | 'resetting' | 'rebooting';
}

export interface App_State {
    connection: Connection_State;
    device: Device_Section;
    firmware: Firmware_Section;
    host_change: Host_Change_Section;
    diagnostics: Diagnostics_Section;
    factory_reset: Factory_Reset_Section;
}

export type Section_Name = Exclude<keyof App_State, 'connection'>;

export interface Customer_Info {
    name: string;
    email: string;
    notes: string;
}

/** App preferences persisted by the main process (not device settings). */
export interface Preferences {
    /** Theme id from src/shared/themes.json. */
    theme: string;
}

/** API exposed by src/preload.js as `window.rs1`. */
export interface Rs1_Bridge {
    get_preferences(): Promise<Preferences>;
    set_preferences(changes: Partial<Preferences>): Promise<Preferences>;

    get_state(): Promise<App_State>;
    on_state_changed(callback: (state: App_State) => void): () => void;
    on_diagnostics_finished(callback: () => void): () => void;

    set_setting(key: string, value: boolean | number): Promise<void>;
    set_host(host_index: number): Promise<void>;
    install_firmware(): Promise<void>;
    factory_reset(): Promise<void>;
    collect_diagnostics(): Promise<void>;
    submit_customer_info(info: Customer_Info): Promise<void>;
    cancel_diagnostics(): Promise<void>;
}
