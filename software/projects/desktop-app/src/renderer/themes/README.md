# Themes

Each theme is one CSS file here that sets the tokens below on `:root[data-theme='<id>']`, plus an
entry in `src/shared/themes.json` (id and display name). The first entry in `themes.json` is the
default, and its CSS also applies to plain `:root`. Brand colors, LEDs, and layout live in
`../theme.css` and are the same in every theme.

| Token | Purpose |
| --- | --- |
| `--bg`, `--bg-glow` | App background and the soft glow at its top |
| `--radius`, `--radius-sm` | Optional: panel and button corner rounding (defaults in `../theme.css`) |
| `--panel-top`, `--panel-bottom`, `--panel-edge`, `--panel-highlight`, `--panel-texture` | Faceplate panels |
| `--button-top`, `--button-bottom`, `--control-cap` | Push buttons, switch and fader caps |
| `--surface-raised`, `--surface-hover`, `--border`, `--border-strong` | Dialogs, tooltips, outlines |
| `--glass`, `--glass-edge`, `--glass-tint` | Recessed display windows |
| `--display`, `--display-dim`, `--display-faint` | Readout color: digits, EQ curve, display labels, graticule |
| `--display-ghost`, `--display-glow` | Unlit-segment strength and readout glow radius |
| `--font-display-label`, `--display-label-size` | Static legends inside display windows (units, scales, "Uptime") |
| `--font-display-text`, `--status-text` | Changing text inside display windows (connection status, EQ drag readout). Numbers always use the 7-segment font |
| `--text`, `--text-secondary`, `--text-muted` | Silkscreen text on panels |
| `--accent`, `--warn` | Selected/focus highlights; warnings (keep distinct from `--display`) |
| `--meter-low`, `--meter-mid`, `--meter-high` | Level meter segments, low to high |
| `--band-1` … `--band-5` | EQ band handles and curves |

To add a theme: copy an existing file, change the tokens, add it to `themes.json`, and import it
in `../main.ts`.
