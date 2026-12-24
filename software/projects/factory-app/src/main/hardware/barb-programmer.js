// @ts-check

const { spawn } = require('child_process');
const fs = require('fs');
const { resolve_tool } = require('./tool-resolver');

const BARB_FLASH_LAYOUT = [
    ['0x1000', 'bootloader'],
    ['0xe0000', 'app'],
    ['0xb000', 'partition_table'],
    ['0xc000', 'ota_data'],
];

function resolve_esptool() {
    return resolve_tool({
        tool: 'esptool',
        environment_variable: 'RS_ESPTOOL_PATH',
        start: __dirname,
    });
}

/**
 * @param {string} port
 * @param {import('../../shared/types').Firmware_Package['barb']} assets
 */
function build_flash_args(port, assets) {
    /** @type {string[]} */
    const args = [
        '--chip', 'esp32',
        '--port', port,
        '--baud', '460800',
        '--before', 'default_reset',
        '--after', 'no_reset',
        'write_flash',
        '--flash_mode', 'dio',
        '--flash_freq', '80m',
        '--flash_size', 'detect',
    ];
    for (const [offset, key] of BARB_FLASH_LAYOUT) {
        const file = assets[/** @type {keyof typeof assets} */ (key)];
        if (!file || !fs.existsSync(file)) {
            throw new Error(`BARB ${key} asset is missing: ${file ?? 'not selected'}`);
        }
        args.push(offset, file);
    }
    return args;
}

/**
 * @param {string} port
 * @param {import('../../shared/types').Firmware_Package['barb']} assets
 * @param {{
 *   command?: ReturnType<typeof resolve_esptool> | null,
 *   spawn_process?: typeof spawn,
 *   on_output?: (chunk: string) => void,
 *   timeout_ms?: number,
 * }} [options]
 */
function program_barb(port, assets, options = {}) {
    const tool = options.command === undefined ? resolve_esptool() : options.command;
    if (!tool) {
        throw new Error('esptool is not available. Install factory tools or set RS_ESPTOOL_PATH.');
    }
    const spawn_process = options.spawn_process ?? spawn;
    const args = [...tool.prefix_args, ...build_flash_args(port, assets)];
    options.on_output?.(`Running: ${tool.command} ${args.join(' ')}\n`);

    return new Promise((resolve, reject) => {
        const child = spawn_process(tool.command, args, {
            cwd: tool.cwd,
            windowsHide: true,
            stdio: ['ignore', 'pipe', 'pipe'],
        });
        let stdout = '';
        let stderr = '';
        let timed_out = false;
        const timeout = setTimeout(() => {
            timed_out = true;
            child.kill();
        }, options.timeout_ms ?? 300_000);
        child.stdout.on('data', data => {
            const chunk = String(data);
            stdout += chunk;
            options.on_output?.(chunk);
        });
        child.stderr.on('data', data => {
            const chunk = String(data);
            stderr += chunk;
            options.on_output?.(chunk);
        });
        child.on('error', error => {
            clearTimeout(timeout);
            reject(error);
        });
        child.on('close', code => {
            clearTimeout(timeout);
            if (timed_out) {
                reject(new Error('BARB programming timed out after 5 minutes'));
                return;
            }
            if (code === 0) {
                resolve({ code, stdout, stderr });
                return;
            }
            const detail = `${stderr}${stdout}`.trim().split('\n').slice(-10).join(' ');
            reject(new Error(`BARB programming failed (exit ${code}): ${detail}`));
        });
    });
}

module.exports = { BARB_FLASH_LAYOUT, build_flash_args, program_barb, resolve_esptool };
