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

module.exports = { User_Error, Cancelled_Error };
