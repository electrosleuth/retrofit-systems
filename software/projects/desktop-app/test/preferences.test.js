const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { Preferences_Store, default_preferences } = require('../src/main/preferences');
const THEMES = require('../src/shared/themes.json');

function temp_file() {
    return path.join(fs.mkdtempSync(path.join(os.tmpdir(), 'rs1-prefs-')), 'nested', 'preferences.json');
}

test('defaults to the first registered theme when no file exists', () => {
    const store = new Preferences_Store(temp_file());
    assert.deepEqual(store.load(), { theme: THEMES[0].id });
    assert.deepEqual(default_preferences(), { theme: 'aqua-vfd' });
});

test('persists changes and reloads them', async () => {
    const file = temp_file();
    const store = new Preferences_Store(file);
    store.load();
    assert.deepEqual(await store.update({ theme: 'amber-glow' }), { theme: 'amber-glow' });
    assert.equal(fs.existsSync(`${file}.tmp`), false, 'temp file renamed into place');
    assert.deepEqual(new Preferences_Store(file).load(), { theme: 'amber-glow' });
});

test('ignores corrupt files and unknown values', () => {
    const file = temp_file();
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.writeFileSync(file, '{not json');
    assert.deepEqual(new Preferences_Store(file).load(), { theme: 'aqua-vfd' });
    fs.writeFileSync(file, JSON.stringify({ theme: 'no-such-theme', extra: 1 }));
    assert.deepEqual(new Preferences_Store(file).load(), { theme: 'aqua-vfd' });
});

test('rejects unknown themes without changing anything', async () => {
    const store = new Preferences_Store(temp_file());
    store.load();
    await assert.rejects(store.update({ theme: 'nope' }), /Unknown theme/);
    assert.equal(store.values.theme, 'aqua-vfd');
});

test('every registered theme has a stylesheet', () => {
    for (const { id } of THEMES) {
        const css = fs.readFileSync(path.join(__dirname, '..', 'src', 'renderer', 'themes', `${id}.css`), 'utf8');
        assert.match(css, new RegExp(`data-theme='${id}'`));
    }
});
