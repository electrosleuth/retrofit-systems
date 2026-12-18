// @ts-check

const DEFAULT_TIMEOUT_MS = 60000;

/**
 * Reassembles one core dump streamed on the binary characteristic. Chunks may arrive before
 * the expected size is known (the size comes in the diag.getCrashCore reply).
 */
class Core_Dump_Receiver {
    /**
     * @param {object} [options]
     * @param {number} [options.timeout_ms]
     */
    constructor(options = {}) {
        this._timeout_ms = options.timeout_ms ?? DEFAULT_TIMEOUT_MS;
        /** @type {any} */
        this._transfer = null;
    }

    get active() {
        return this._transfer !== null;
    }

    get received_bytes() {
        return this._transfer ? this._transfer.received_bytes : 0;
    }

    /**
     * @param {(received_bytes: number, expected_size: number | null) => void} [on_progress]
     * @returns {Promise<Uint8Array>} resolves with the assembled dump
     */
    begin(on_progress = () => {}) {
        this.abort(new Error('Another core dump transfer started'));

        /** @type {any} */
        const transfer = {
            chunks: [],
            received_bytes: 0,
            expected_size: null,
            on_progress,
        };
        const promise = new Promise((resolve, reject) => {
            transfer.resolve = resolve;
            transfer.reject = reject;
        });
        transfer.timeout = setTimeout(
            () => this.abort(new Error('Timed out waiting for core dump data')),
            this._timeout_ms
        );
        this._transfer = transfer;
        return /** @type {Promise<Uint8Array>} */ (promise);
    }

    /** @param {number} expected_size */
    set_expected_size(expected_size) {
        const transfer = this._transfer;
        if (!transfer) {
            throw new Error('No core dump transfer is in progress');
        }
        if (!Number.isInteger(expected_size) || expected_size < 0) {
            throw new Error(`Invalid core dump size: ${expected_size}`);
        }
        transfer.expected_size = expected_size;
        this._complete_if_ready();
    }

    /**
     * @param {number} offset
     * @param {Uint8Array} payload
     */
    handle_chunk(offset, payload) {
        const transfer = this._transfer;
        if (!transfer) {
            return;
        }
        if (transfer.chunks.some((/** @type {any} */ chunk) => chunk.offset === offset)) {
            console.warn(`Ignoring duplicate core dump chunk at offset ${offset}`);
            return;
        }
        if (transfer.expected_size !== null && offset + payload.length > transfer.expected_size) {
            this.abort(new Error(
                `Core dump chunk at offset ${offset} exceeds expected size ${transfer.expected_size}`
            ));
            return;
        }

        transfer.chunks.push({ offset, data: payload });
        transfer.chunks.sort((/** @type {any} */ a, /** @type {any} */ b) => a.offset - b.offset);
        transfer.received_bytes += payload.length;
        transfer.on_progress(transfer.received_bytes, transfer.expected_size);
        this._complete_if_ready();
    }

    /** @param {Error} error */
    abort(error) {
        const transfer = this._transfer;
        if (!transfer) {
            return;
        }
        clearTimeout(transfer.timeout);
        this._transfer = null;
        transfer.reject(error);
    }

    _complete_if_ready() {
        const transfer = this._transfer;
        if (!transfer || transfer.expected_size === null ||
            transfer.received_bytes < transfer.expected_size) {
            return;
        }
        if (transfer.received_bytes > transfer.expected_size) {
            this.abort(new Error(
                `Received ${transfer.received_bytes} bytes for a ${transfer.expected_size}-byte core dump`
            ));
            return;
        }

        const assembled = new Uint8Array(transfer.expected_size);
        let expected_offset = 0;
        for (const chunk of transfer.chunks) {
            if (chunk.offset !== expected_offset) {
                return;
            }
            assembled.set(chunk.data, chunk.offset);
            expected_offset += chunk.data.length;
        }
        if (expected_offset !== transfer.expected_size) {
            return;
        }

        clearTimeout(transfer.timeout);
        this._transfer = null;
        transfer.resolve(assembled);
    }
}

module.exports = { Core_Dump_Receiver };
