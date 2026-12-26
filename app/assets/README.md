# Icon and logo

| File | Use |
|---|---|
| `icon.svg`, `icon.png` | The app icon from 128 pixels |
| `icon-small.svg`, `icon-small.png` | The app icon up to 64 pixels. It has 8 steps, not 16, so that it stays clear |
| `mark.svg` | The logo without the background, for the splash screen |

The ring is a pattern of 16 steps. The knob points at the orange step: the model writes the pattern, and you change it.

Change the SVG files only. Then make the PNG files again:

```bash
rsvg-convert -w 1024 app/assets/icon.svg -o app/assets/icon.png
```

```bash
rsvg-convert -w 64 app/assets/icon-small.svg -o app/assets/icon-small.png
```
