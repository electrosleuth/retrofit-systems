import { mount } from 'svelte';
import '@fontsource/barlow/400.css';
import '@fontsource/barlow/500.css';
import '@fontsource/barlow/600.css';
import '@fontsource/barlow/700.css';
import '@fontsource/barlow-semi-condensed/500.css';
import '@fontsource/barlow-semi-condensed/600.css';
import './theme.css';
import App from './App.svelte';
import { start_state_sync } from './lib/app-state.svelte';
import { load_segment_fonts } from './lib/fonts';

load_segment_fonts();
start_state_sync();

export default mount(App, { target: document.getElementById('app')! });
