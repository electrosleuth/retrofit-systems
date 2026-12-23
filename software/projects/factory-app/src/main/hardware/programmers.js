// @ts-check

const PROGRAMMERS = {
    ric: {
        id: 'ric',
        name: 'RIC programmer',
        vendor_id: '2e8a',
        product_id: '000c',
    },
    barb: {
        id: 'barb',
        name: 'BARB programmer',
        vendor_id: '0403',
        product_id: '6010',
    },
};

/** @param {string | undefined} value */
function normalize_id(value) {
    return String(value ?? '').replace(/^0x/i, '').toLowerCase().padStart(4, '0');
}

/**
 * @param {import('../../shared/types').Serial_Port_Info} port
 * @param {string} vendor_id
 * @param {string} product_id
 */
function port_matches(port, vendor_id, product_id) {
    if (normalize_id(port.vendorId) === vendor_id && normalize_id(port.productId) === product_id) {
        return true;
    }

    const pnp_id = String(port.pnpId ?? '').toLowerCase();
    return pnp_id.includes(`vid_${vendor_id}`) && pnp_id.includes(`pid_${product_id}`);
}

/** @param {import('../../shared/types').Serial_Port_Info} port */
function interface_rank(port) {
    const identity = `${port.pnpId ?? ''} ${port.locationId ?? ''}`.toLowerCase();
    if (/(?:if|mi_|:)[_-]?01(?:\D|$)/.test(identity)
        || /(?:[+_&-])b(?:\D|$)/.test(identity)) {
        return 0;
    }
    if (/(?:if|mi_|:)[_-]?00(?:\D|$)/.test(identity)
        || /(?:[+_&-])a(?:\D|$)/.test(identity)) {
        return 1;
    }
    return 2;
}

/**
 * SerialPort sorting is not guaranteed to be numeric across ttyACM/ttyUSB and COM ports.
 * @param {string} left
 * @param {string} right
 */
function compare_port_path(left, right) {
    return left.localeCompare(right, undefined, { numeric: true });
}

/**
 * @param {import('../../shared/types').Serial_Port_Info[]} ports
 * @returns {import('../../shared/types').Serial_Port_Info[]}
 */
function sort_ports(ports) {
    const ranked = ports.map(port => ({ port, rank: interface_rank(port) }));
    const identifiable_interface = ranked.some(item => item.rank < 2);
    return ranked
        .sort((left, right) => left.rank - right.rank
            || (identifiable_interface
                ? compare_port_path(left.port.path, right.port.path)
                : compare_port_path(right.port.path, left.port.path)))
        .map(item => item.port);
}

/**
 * @param {'ric' | 'barb'} id
 * @param {import('../../shared/types').Serial_Port_Info[]} ports
 * @returns {import('../../shared/types').Programmer_State}
 */
function resolve_programmer(id, ports) {
    const programmer = PROGRAMMERS[id];
    const matches = sort_ports(ports.filter(port => port_matches(port, programmer.vendor_id, programmer.product_id)));
    return {
        id,
        name: programmer.name,
        usb_id: `${programmer.vendor_id}:${programmer.product_id}`,
        connection: matches.length === 0 ? 'missing' : 'resolved',
        selected_port: matches[0]?.path ?? null,
        serial_number: matches[0]?.serialNumber ?? null,
        candidate_ports: matches.map(port => ({
            path: port.path,
            manufacturer: port.manufacturer,
            serialNumber: port.serialNumber,
            pnpId: port.pnpId,
            locationId: port.locationId,
            vendorId: port.vendorId,
            productId: port.productId,
        })),
    };
}

/**
 * @param {import('../../shared/types').Serial_Port_Info[]} ports
 */
function detect_programmers(ports) {
    return {
        ric: resolve_programmer('ric', ports),
        barb: resolve_programmer('barb', ports),
    };
}

module.exports = {
    PROGRAMMERS,
    compare_port_path,
    detect_programmers,
    normalize_id,
    port_matches,
    resolve_programmer,
    sort_ports,
};
