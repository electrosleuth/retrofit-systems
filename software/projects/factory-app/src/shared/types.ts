export type Programmer_Id = 'ric' | 'barb';
export type Programmer_Connection = 'missing' | 'detected' | 'resolved';

export interface Serial_Port_Info {
    path: string;
    manufacturer?: string;
    serialNumber?: string;
    pnpId?: string;
    locationId?: string;
    vendorId?: string;
    productId?: string;
}

export interface Programmer_State {
    id: Programmer_Id;
    name: string;
    usb_id: string;
    connection: Programmer_Connection;
    selected_port: string | null;
    serial_number: string | null;
    candidate_ports: Serial_Port_Info[];
}

export type Otp_State = 'not-detected' | 'reading' | 'ready' | 'virgin' | 'error';

export interface Barb_Otp {
    state: Otp_State;
    product_id: number | null;
    serial: string | null;
    error: string | null;
    read_at: string | null;
}

export interface Factory_State {
    programmers: Record<Programmer_Id, Programmer_State>;
    barb_otp: Barb_Otp;
    scanning: boolean;
    discovery_error: string | null;
    updated_at: string | null;
}

export interface Factory_Bridge {
    get_state(): Promise<Factory_State>;
    refresh(): Promise<Factory_State>;
    read_barb_otp(): Promise<Factory_State>;
    on_state_changed(callback: (state: Factory_State) => void): () => void;
}
