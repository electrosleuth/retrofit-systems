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

export interface Product_Definition {
    id: string;
    name: string;
    model: string;
    product_id: number;
    fw_project_name: string;
    initial_defaults: {
        hw_variant: string;
        hw_revision: string;
        cm_id: string;
        sequence: number;
    };
}

export interface Serial_Fields {
    hw_variant: string;
    hw_revision: string;
    cm_id: string;
    week: string;
    year: string;
    sequence: string;
}

export interface Firmware_Package {
    path: string;
    name: string;
    valid: boolean;
    errors: string[];
    ric: {
        version: string | null;
        combined_elf: string | null;
    };
    barb: {
        version: string | null;
        app: string | null;
        bootloader: string | null;
        partition_table: string | null;
        ota_data: string | null;
    };
}

export interface Preparation_Steps {
    write_barb_otp: boolean;
    program_barb: boolean;
    program_ric: boolean;
    execute_tests: boolean;
}

export interface Preparation_State {
    products: Product_Definition[];
    selected_product: Product_Definition;
    serial_fields: Serial_Fields;
    serial_preview: string | null;
    field_errors: Partial<Record<keyof Serial_Fields, string>>;
    firmware_package: Firmware_Package | null;
    steps: Preparation_Steps;
    ready: boolean;
    otp_ready: boolean;
    barb_ready: boolean;
    database_path: string;
    execution_available: boolean;
    execution_message: string;
}

export interface Otp_Write_Result {
    serial: string;
    product_id: number;
    verified: boolean;
    warning: string | null;
    wrote_otp: boolean;
    programmed_barb: boolean;
    preparation: Preparation_State;
}

export interface Factory_Bridge {
    get_state(): Promise<Factory_State>;
    refresh(): Promise<Factory_State>;
    read_barb_otp(): Promise<Factory_State>;
    get_preparation(): Promise<Preparation_State>;
    select_product(product_id: string): Promise<Preparation_State>;
    update_serial(fields: Partial<Serial_Fields>): Promise<Preparation_State>;
    choose_firmware_package(): Promise<Preparation_State | null>;
    update_steps(steps: Partial<Preparation_Steps>): Promise<Preparation_State>;
    write_barb_otp(): Promise<Otp_Write_Result | null>;
    start_finalization(): Promise<Otp_Write_Result | null>;
    on_finalization_output(callback: (chunk: string) => void): () => void;
    on_state_changed(callback: (state: Factory_State) => void): () => void;
}
