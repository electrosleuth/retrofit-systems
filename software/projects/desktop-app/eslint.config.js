const js = require('@eslint/js');
const globals = require('globals');

// Main process, preload, tests, and tooling. The Svelte/TypeScript renderer is checked by
// svelte-check (`npm run typecheck`).
module.exports = [
    {
        ignores: ['dist/**', 'build/**', 'node_modules/**', 'src/renderer/**'],
    },
    js.configs.recommended,
    {
        files: ['**/*.js'],
        languageOptions: {
            sourceType: 'commonjs',
            globals: { ...globals.node },
        },
    },
    {
        files: ['**/*.mjs'],
        languageOptions: {
            sourceType: 'module',
            globals: { ...globals.node },
        },
    },
    {
        rules: {
            'no-unused-vars': ['error', { args: 'none', caughtErrors: 'none' }],
        },
    },
];
