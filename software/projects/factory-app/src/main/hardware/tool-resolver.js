// @ts-check

const fs = require('fs');
const path = require('path');

/** @typedef {{ command: string, prefix_args: string[], cwd?: string }} Tool_Command */

/** @param {string} command */
function executable_exists(command) {
    if (command.includes(path.sep)) {
        try {
            fs.accessSync(command, fs.constants.X_OK);
            return true;
        } catch {
            return false;
        }
    }
    const extensions = process.platform === 'win32'
        ? (process.env.PATHEXT ?? '.EXE;.CMD;.BAT').split(';')
        : [''];
    for (const directory of (process.env.PATH ?? '').split(path.delimiter)) {
        for (const extension of extensions) {
            try {
                fs.accessSync(path.join(directory, `${command}${extension}`), fs.constants.X_OK);
                return true;
            } catch {
                // Continue searching.
            }
        }
    }
    return false;
}

/** @param {string} start @param {string} tool */
function find_repository_venv_tool(start, tool) {
    const names = process.platform === 'win32'
        ? [['.venv', 'Scripts', `${tool}.exe`], ['.venv', 'Scripts', `${tool}.py`]]
        : [['.venv', 'bin', tool], ['.venv', 'bin', `${tool}.py`]];
    let directory = path.resolve(start);
    while (true) {
        for (const parts of names) {
            const candidate = path.join(directory, ...parts);
            if (executable_exists(candidate)) {
                return candidate;
            }
        }
        const parent = path.dirname(directory);
        if (parent === directory) {
            return null;
        }
        directory = parent;
    }
}

/**
 * @param {{
 *   tool: 'esptool' | 'espefuse',
 *   environment_variable: 'RS_ESPTOOL_PATH' | 'RS_ESPEFUSE_PATH',
 *   start: string,
 * }} options
 * @returns {Tool_Command | null}
 */
function resolve_tool({ tool, environment_variable, start }) {
    const configured_path = process.env[environment_variable];
    if (configured_path) {
        if (!fs.existsSync(configured_path)) {
            throw new Error(`${environment_variable} does not exist: ${configured_path}`);
        }
        return path.extname(configured_path).toLowerCase() === '.py'
            ? {
                command: process.env.RS_PYTHON_PATH || (process.platform === 'win32' ? 'python.exe' : 'python3'),
                prefix_args: [configured_path],
                cwd: path.dirname(configured_path),
            }
            : { command: configured_path, prefix_args: [] };
    }

    const executable_name = process.platform === 'win32' ? `${tool}.exe` : tool;
    const resources_path = /** @type {NodeJS.Process & { resourcesPath?: string }} */ (process).resourcesPath;
    if (resources_path) {
        const bundled = path.join(resources_path, 'tools', executable_name);
        if (executable_exists(bundled)) {
            return { command: bundled, prefix_args: [] };
        }
    }

    for (const command of [`${tool}.py`, tool]) {
        if (executable_exists(command)) {
            return { command, prefix_args: [] };
        }
    }

    const idf_environment = process.env.IDF_PYTHON_ENV_PATH;
    if (idf_environment) {
        const candidate = process.platform === 'win32'
            ? path.join(idf_environment, 'Scripts', `${tool}.exe`)
            : path.join(idf_environment, 'bin', tool);
        if (executable_exists(candidate)) {
            return { command: candidate, prefix_args: [] };
        }
    }

    const repository_tool = find_repository_venv_tool(start, tool);
    return repository_tool ? { command: repository_tool, prefix_args: [] } : null;
}

module.exports = { executable_exists, find_repository_venv_tool, resolve_tool };
