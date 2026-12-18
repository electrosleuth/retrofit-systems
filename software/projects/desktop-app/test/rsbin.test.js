const test = require('node:test');
const assert = require('node:assert/strict');
const zlib = require('zlib');
const { parse_rsbin, Rsbin_Error } = require('../src/main/rsbin');

function build_rsbin(header, binary) {
    return Buffer.concat([Buffer.from(JSON.stringify(header)), Buffer.from([0]), binary]);
}

const rcu = Buffer.from('rcu-image-bytes');
const esp = Buffer.from('esp-image-bytes-longer');

function multi_bin_header(overrides = {}) {
    return {
        compat: 'es-rs1',
        version: 'r1',
        bins: {
            rcu: { offset: 0, len: rcu.length, crc: zlib.crc32(rcu) },
            esp: { offset: rcu.length, len: esp.length, crc: zlib.crc32(esp) },
            ...overrides,
        },
    };
}

test('parses a multi-image package in install order', () => {
    const pkg = parse_rsbin(build_rsbin(multi_bin_header(), Buffer.concat([rcu, esp])));
    assert.equal(pkg.compat, 'es-rs1');
    assert.equal(pkg.version, 'r1');
    assert.deepEqual(pkg.images.map(i => i.target), ['rcu', 'esp']);
    assert.deepEqual(Buffer.from(pkg.images[0].data), rcu);
    assert.deepEqual(Buffer.from(pkg.images[1].data), esp);
    assert.equal(pkg.images[1].encrypted, false);
});

test('installs RCU before ESP regardless of header order', () => {
    const header = multi_bin_header();
    header.bins = { esp: header.bins.esp, rcu: header.bins.rcu };
    const pkg = parse_rsbin(build_rsbin(header, Buffer.concat([rcu, esp])));
    assert.deepEqual(pkg.images.map(i => i.target), ['rcu', 'esp']);
});

test('treats a header without "bins" as a legacy encrypted ESP image', () => {
    const pkg = parse_rsbin(build_rsbin({ compat: 'es-rs1', version: 'old' }, esp));
    assert.equal(pkg.images.length, 1);
    assert.equal(pkg.images[0].target, 'esp');
    assert.equal(pkg.images[0].encrypted, true);
    assert.deepEqual(Buffer.from(pkg.images[0].data), esp);
});

test('rejects malformed packages', () => {
    const cases = {
        'no terminator': Buffer.from('{"compat":"es-rs1"}'),
        'bad JSON': Buffer.concat([Buffer.from('{nope'), Buffer.from([0])]),
        'missing compat': build_rsbin({ bins: {} }, Buffer.alloc(0)),
        'no images': build_rsbin({ compat: 'x', bins: {} }, Buffer.alloc(0)),
        'out of bounds': build_rsbin(
            multi_bin_header({ esp: { offset: rcu.length, len: esp.length + 1, crc: zlib.crc32(esp) } }),
            Buffer.concat([rcu, esp])
        ),
        'bad crc': build_rsbin(
            multi_bin_header({ rcu: { offset: 0, len: rcu.length, crc: 1234 } }),
            Buffer.concat([rcu, esp])
        ),
        'missing crc': build_rsbin(
            multi_bin_header({ rcu: { offset: 0, len: rcu.length } }),
            Buffer.concat([rcu, esp])
        ),
    };
    for (const [name, bytes] of Object.entries(cases)) {
        assert.throws(() => parse_rsbin(bytes), Rsbin_Error, name);
    }
});
