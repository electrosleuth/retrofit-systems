const js = require('@eslint/js');
const globals = require('globals');

module.exports = [
    {
        ignores: ['dist/**', 'node_modules/**', 'src/renderer/nouislider.min.js'],
    },
    js.configs.recommended,
    {
        files: ['src/main/**/*.js', 'src/preload.js', 'test/**/*.js', 'eslint.config.js'],
        languageOptions: {
            sourceType: 'commonjs',
            globals: { ...globals.node },
        },
    },
    {
        // Renderer scripts are classic <script> files sharing one global scope.
        files: ['src/renderer/**/*.js'],
        languageOptions: {
            sourceType: 'script',
            globals: { ...globals.browser, noUiSlider: 'readonly' },
        },
        rules: {
            'no-unused-vars': ['error', { vars: 'local', args: 'none' }],
        },
    },
    {
        files: ['src/renderer/ui-controller.js'],
        languageOptions: {
            globals: { StereoMeter: 'readonly' },
        },
    },
    {
        files: ['src/main/**/*.js', 'src/preload.js', 'test/**/*.js'],
        rules: {
            'no-unused-vars': ['error', { args: 'none', caughtErrors: 'none' }],
        },
    },
];
