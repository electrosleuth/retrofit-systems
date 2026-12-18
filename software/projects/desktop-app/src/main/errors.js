// @ts-check

/** Thrown for problems the user can act on; the message is shown to the user as-is. */
class UserError extends Error {
    /** @param {string} message */
    constructor(message) {
        super(message);
        this.name = 'UserError';
    }
}

/** Thrown when the user cancels an in-progress operation. */
class CancelledError extends Error {
    constructor() {
        super('Cancelled');
        this.name = 'CancelledError';
    }
}

module.exports = { UserError, CancelledError };
