// @ts-check

/** Thrown for problems the user can act on; the message is shown to the user as-is. */
class User_Error extends Error {
    /** @param {string} message */
    constructor(message) {
        super(message);
        this.name = 'User_Error';
    }
}

/** Thrown when the user cancels an in-progress operation. */
class Cancelled_Error extends Error {
    constructor() {
        super('Cancelled');
        this.name = 'Cancelled_Error';
    }
}

/**
 * The BLE link dropped (or changed) before an operation finished. Expected whenever the device
 * powers off or reboots, so callers usually handle it quietly.
 */
class Disconnected_Error extends Error {
    /** @param {string} [message] */
    constructor(message = 'BLE device disconnected') {
        super(message);
        this.name = 'Disconnected_Error';
    }
}

module.exports = { User_Error, Cancelled_Error, Disconnected_Error };
