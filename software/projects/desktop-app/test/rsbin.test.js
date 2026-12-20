const test = require('node:test');
const assert = require('node:assert/strict');
const zlib = require('zlib');
const { parse_rsbin, Rsbin_Error } = require('../src/main/rsbin');

function build_rsbin(header, binary) {
    return Buffer.concat([Buffer.from(JSON.stringify(header)), Buffer.from([0]), binary]);
}

const ric = Buffer.from('ric-image-bytes');
const barb = Buffer.from('barb-image-bytes-longer');

function multi_bin_header(overrides = {}) {
    return {
        compat: 'es-rs1',
        version: 'r1',
        bins: {
            ric: { offset: 0, len: ric.length, crc: zlib.crc32(ric) },
            barb: { offset: ric.length, len: barb.length, crc: zlib.crc32(barb) },
            ...overrides,
        },
    };
}

test('parses a multi-image package in install order', () => {
    const pkg = parse_rsbin(build_rsbin(multi_bin_header(), Buffer.concat([ric, barb])));
    assert.equal(pkg.compat, 'es-rs1');
    assert.equal(pkg.version, 'r1');
    assert.deepEqual(pkg.images.map(i => i.target), ['ric', 'barb']);
    assert.deepEqual(Buffer.from(pkg.images[0].data), ric);
    assert.deepEqual(Buffer.from(pkg.images[1].data), barb);
    assert.equal(pkg.images[1].encrypted, false);
});

test('installs RIC before BARB regardless of header order', () => {
    const header = multi_bin_header();
    header.bins = { barb: header.bins.barb, ric: header.bins.ric };
    const pkg = parse_rsbin(build_rsbin(header, Buffer.concat([ric, barb])));
    assert.deepEqual(pkg.images.map(i => i.target), ['ric', 'barb']);
});

test('rejects legacy headers without "bins"', () => {
    assert.throws(
        () => parse_rsbin(build_rsbin({ compat: 'es-rs1', version: 'old' }, barb)),
        Rsbin_Error
    );
});

test('rejects malformed packages', () => {
    const cases = {
        'no terminator': Buffer.from('{"compat":"es-rs1"}'),
        'bad JSON': Buffer.concat([Buffer.from('{nope'), Buffer.from([0])]),
        'missing compat': build_rsbin({ bins: {} }, Buffer.alloc(0)),
        'no images': build_rsbin({ compat: 'x', bins: {} }, Buffer.alloc(0)),
        'out of bounds': build_rsbin(
            multi_bin_header({ barb: { offset: ric.length, len: barb.length + 1, crc: zlib.crc32(barb) } }),
            Buffer.concat([ric, barb])
        ),
        'bad crc': build_rsbin(
            multi_bin_header({ ric: { offset: 0, len: ric.length, crc: 1234 } }),
            Buffer.concat([ric, barb])
        ),
        'missing crc': build_rsbin(
            multi_bin_header({ ric: { offset: 0, len: ric.length } }),
            Buffer.concat([ric, barb])
        ),
    };
    for (const [name, bytes] of Object.entries(cases)) {
        assert.throws(() => parse_rsbin(bytes), Rsbin_Error, name);
    }
});
