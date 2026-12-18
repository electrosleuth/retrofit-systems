import { mount } from 'svelte';
import '@fontsource/barlow/400.css';
import '@fontsource/barlow/500.css';
import '@fontsource/barlow/600.css';
import '@fontsource/barlow/700.css';
import '@fontsource/barlow-semi-condensed/500.css';
import '@fontsource/barlow-semi-condensed/600.css';
import '@fontsource/doto/700.css';
import './theme.css';
import './themes/aqua-vfd.css';
import './themes/amber-glow.css';
import './themes/chunky-green.css';
import App from './App.svelte';
import { start_state_sync } from './lib/app-state.svelte';
import { load_segment_fonts } from './lib/fonts';
import { load_theme } from './lib/theme.svelte';

load_segment_fonts();
start_state_sync();
await load_theme();

export default mount(App, { target: document.getElementById('app')! });
