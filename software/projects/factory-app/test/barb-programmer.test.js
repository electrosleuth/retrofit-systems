const test = require('node:test');
const assert = require('node:assert/strict');
const { EventEmitter } = require('events');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { build_flash_args, program_barb } = require('../src/main/hardware/barb-programmer');

function assets() {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'rs1-barb-flash-'));
    const files = {
        bootloader: path.join(root, 'bootloader.bin'),
        app: path.join(root, 'app.bin'),
        partition_table: path.join(root, 'partitions.bin'),
        ota_data: path.join(root, 'ota.bin'),
    };
    for (const file of Object.values(files)) {
        fs.writeFileSync(file, file);
    }
    return files;
}

test('builds BARB flash arguments from the generated ESP-IDF layout', () => {
    const files = assets();
    assert.deepEqual(build_flash_args('/dev/ttyUSB2', files), [
        '--chip', 'esp32',
        '--port', '/dev/ttyUSB2',
        '--baud', '460800',
        '--before', 'default_reset',
        '--after', 'no_reset',
        'write_flash',
        '--flash_mode', 'dio',
        '--flash_freq', '80m',
        '--flash_size', 'detect',
        '0x1000', files.bootloader,
        '0xe0000', files.app,
        '0xb000', files.partition_table,
        '0xc000', files.ota_data,
    ]);
});

test('streams BARB programming output and resolves on success', async () => {
    const files = assets();
    const child = new EventEmitter();
    child.stdout = new EventEmitter();
    child.stderr = new EventEmitter();
    const output = [];
    let command;
    let args;
    const promise = program_barb('/dev/ttyUSB2', files, {
        command: { command: 'esptool', prefix_args: [] },
        spawn_process: (next_command, next_args) => {
            command = next_command;
            args = next_args;
            queueMicrotask(() => {
                child.stdout.emit('data', Buffer.from('Writing at 0x...\\n'));
                child.stderr.emit('data', Buffer.from('progress\\n'));
                child.emit('close', 0);
            });
            return child;
        },
        on_output: chunk => output.push(chunk),
    });

    const result = await promise;
    assert.equal(command, 'esptool');
    assert.equal(args[0], '--chip');
    assert.match(result.stdout, /Writing/);
    assert.match(output.join(''), /Running:/);
    assert.match(output.join(''), /progress/);
});

test('reports BARB programming failure with captured output', async () => {
    const child = new EventEmitter();
    child.stdout = new EventEmitter();
    child.stderr = new EventEmitter();
    const promise = program_barb('/dev/ttyUSB2', assets(), {
        command: { command: 'esptool', prefix_args: [] },
        spawn_process: () => {
            queueMicrotask(() => {
                child.stderr.emit('data', Buffer.from('Failed to connect\\n'));
                child.emit('close', 2);
            });
            return child;
        },
    });
    await assert.rejects(promise, /exit 2.*Failed to connect/);
});
