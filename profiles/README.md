# Mono3DS presentation profiles

Open **Game Properties → Mono3DS** and choose **New custom** or **Import**. Preview the settings and choose **OK** or **Apply**. **Export** writes a shareable `.mono` file. **Official defaults** removes the local override on confirmation. Imports are Community profiles, edits become Custom, and only the built-in defaults are Official. Names and authors are self-reported.

[Ocarina of Time 3D example](Ocarina-AQEE.mono) enables the existing compact touch display for one US executable. Use **Export** on your own game to obtain its identity. Import separately for each title.

## Mono3DS-1

Use printable ASCII, one `key=value` per line, LF or CRLF, up to 8192 bytes. No quotes, comments or extra spaces. Unknown or duplicate keys are rejected except for distinct build entries.

| Required key | Value |
| --- | --- |
| format | `Mono3DS-1` |
| name, author, version | Three separate fields of 1–64 characters each |
| build | `title,revision,text` repeated for 1–16 builds. Title and text are 16 hexadecimal digits each. Revision is the decimal NCCH remaster version (0–65535). Text is FNV-1a 64 of the executable text section. All three must match. |
| states | Allowed editor presets, a comma-separated subset of `auto,primary,overlay,dual` |
| mono_mode | Default preset, 0–3 in that order. Must appear in states. |

Optional keys use built-in defaults when omitted.

- `mono_position` 0–5 selects adaptive, top left, top right, bottom left, bottom right or centre. `mono_overlay_percent` 40–100, `mono_opacity` 20–100 and `mono_menu_scale` 70–130 are percentages.
- `crop=0,0,320,240` gives left, top, width and height in touch pixels. Minimum 8 × 8 within 320 × 240. Applies only to the Overlay preset. Quick-peek and manual overrides retain the full interface.
- `mono_peek_hold` selects toggle (0, default) or hold (1). `mono_peek` 0–5 selects off, L3, Select, L, R or Y. `mono_cursor` 0–2 selects off, while peeking or when visible. `mono_press` 0–4 selects R, L, A, Y or Select. Use distinct peek and press buttons.
- `mono_map_enabled` and `mono_move_details` are 0 or 1. `mono_map_corner` 0–3 selects top left, top right, bottom left or bottom right. `mono_map_size` 18–42 and `mono_map_opacity` 30–100 are percentages.

Use the Mono3DS layout with stereo off. Automatic state detection, game-specific maps and native menus require built-in support. Profiles cannot define memory addresses, scripts or plugins. Unsupported builds ignore the external settings. The fingerprint identifies a build and does not authenticate its author.
