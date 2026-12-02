# Film recipes for the Olympus E-M10 Mark II

Fuji-style film recipes inside the camera: pick a recipe with one button, shoot, and the JPEG comes
out with that recipe's colour, tone curve, grain and split toning. No editing afterwards. The recipes
stay close to the Fujifilm film simulations they are modelled on rather than being heavy filters.

This is an extension of the **main** plugin of [fenykl](https://github.com/atx/fenykl) by Josef
Gajdusek. The research behind it (firmware analysis, recipe fitting, camera test logs) lives in
[olympus-film-recipes-lab](https://github.com/Jakob-zett/olympus-film-recipes-lab).

> [!WARNING]
> Experimental. It runs on one camera (E-M10 II, firmware 1.4) and has been tested there over
> several camera runs, but it changes how the camera processes images. Nothing is written to the
> camera's flash by the plugin: remove `FENYKL.BIN` from the card and the camera is stock again.
> Read the upstream warnings in the [README](../README.md) before installing the fenykl loader.

## The recipes

| Name in the viewfinder | Based on (look) | Grain | Grain size | Split toning | Idea |
|---|---|---|---|---|---|
| Stock | – | Off | Off | Off | the camera's own black-and-white Grainy Film |
| Kodachrome64 | Classic Chrome | Weak | Off | Look | Kodachrome 64 slide film, fine grain |
| Saul Leiter | Leiter (own grade) | Weak | x1.5 | Look | Saul Leiter's 1950s colour street photos |
| Portra 400 | Classic Chrome | Strong | Off | Look | the popular Portra-400 style on Classic Chrome |
| Superia 400 | Classic Negative | Strong | x2 | Look | Superia consumer negative, coarse grain |
| Portra 160 | PRO Neg. Std | Weak | x1.5 | Look | soft portrait negative |
| Velvia 50 | Velvia | Weak | Off | Look | saturated landscape slide film |
| CineStill800 | Eterna | Strong | x2 | Look | cinema film at night (without the tungsten white balance) |
| BleachBypass | Eterna Bleach Bypass | Weak | x1.5 | Look | hard, desaturated |
| Tri-X 400 | Acros + yellow filter | Strong | x2 | Off | pushed Tri-X |
| Delta 3200 | Acros + red filter | Heavy | x3 | Off | very coarse high-speed black and white |
| Reala 100 | Reala Ace | None | Off | Look | clean everyday colour |
| Acros 100 | Acros | None | Off | Off | clean black and white |

Each look is a full 12-colour hue/saturation/lightness table, a tone curve and white-balance gains,
fitted on a desktop model against the official Fujifilm F-Log2 LUTs (median ΔE2000 1.6–2.8 for the
colour looks, ΔL* about 1.7 for the black-and-white ones). These are model numbers, not a
measurement against a real Fuji camera.

## What the plugin does

- **One button for everything.** A Button Function entry **Next recipe** steps through the table
  above. It sets all five Look options at once (look, grain, grain size, tint, vignette).
- **Recipe name in the viewfinder** for 2.5 s after a change and whenever live view starts
  (option *Recipe name*: Brief / Always / Off), on the rear screen and in the EVF.
- **Recipe name in the photo**: with *Name in EXIF* on, the EXIF Artist field reads e.g.
  `fenykl: Portra 400 (ClassicChrome)`. Only in RAM: your own copyright settings are not touched.
- **Starts in film mode**: with *Start mode = FilmMode* the camera switches itself to picture mode
  ART Grainy Film I at power-on in P/A/S/M, so there is no switching between P and ART.
- **No wrong photo after a fast press**: the camera develops each JPEG about a second after the
  shutter. A press during that second is held until the photo is done, so a photo never gets the
  next recipe's colours.
- **Auto update**: a new recipe reaches the next photo without changing the picture mode.
- **Film roll** (optional, off by default): shoot a roll of 12, 24 or 36 frames with one recipe,
  with a frame counter in the viewfinder. See below.

### Film roll

With *Film roll* on `12`, `24` or `36` the camera behaves like it has a roll of film in it:

- A **frame counter** such as `12/36` shows in the live view (INFO screens, under the `PRE` tag of
  pre-capture). It turns yellow when the roll is full. You can keep shooting: frames past the end
  count on (`37/36`), as a real roll gives one or two more.
- **One recipe per roll.** Before the first frame, *Next recipe* / *Next look* pick the roll's
  recipe as usual. Once the first frame is taken the button refuses and shows `Film 12/36` instead.
  The settings tab still changes anything, as a way out.
- **New roll:** on a full roll, the next press of the button loads a new roll (counter back to 0) and
  picks its recipe in the same press. Changing *Film roll* in the settings tab also starts a new roll.
- The counter is the option *Roll frame* and is saved, so a roll survives a power-off. Set it to `0`
  in the settings tab to rewind.
- `Off` turns all of it off: no counter, and the button works as before.

### Trap focus (Show and Shoot)

For manual focus, especially adapted manual lenses: with *Trap focus* on `Show` or `Shoot`, in MF the
camera watches the contrast of the AF area and the tag **TRAP** (under the film roll counter) turns
**green** for a second the moment the subject comes into focus: when the contrast has risen clearly
and just passed its best, or has risen and stopped at its top. Use `Show` as a focus confirmation
while you turn the ring or rock back and forth.

- Works in MF stills live view with the shutter button up (a half press pauses it), on the INFO
  screens where the HUD shows. The camera must have framed once in S-AF or C-AF since power-on (the
  focus meter needs that too).
- *Trap sens* `Low` / `Mid` / `High`: how big the rise in contrast must be. `High` reacts to subtle
  subjects, `Low` only to clear ones.
- `Shoot` also **takes the picture** at that moment, as if you pressed the shutter button: the
  plugin presses it half way, fully once the camera is ready, and lets go of both as soon as the
  exposure has begun. One photo per trigger; after it the trap needs a few frames of live view and
  a two-second pause before it can fire again. It does not fire while pre-capture is armed (turn
  *Pre-capture* off, or leave the silent sequential H drive), outside the stills live view or in
  movie. Pressing the real shutter button during the sequence cancels it; the plugin lets go of its
  presses once you let go.
- If the plugin could not let go of its presses (it never should), the tag turns **yellow** and
  `Shoot` stops firing; a full press of the real shutter button puts the keys right, and setting
  *Trap focus* to another value and back turns `Shoot` on again. The log (`release` in
  `FENYKL.LOG`) says what happened.
- The log lines (`trap` in `FENYKL.LOG`: every trigger with its contrast values, every shot asked
  for; `release`: every photo with its timing, every refusal) are what tunes it.

Turn the camera's own image review off (MENU > Setup menu > Rec View: Off) if you want the
"don't look at it until it is developed" feeling as well.

### Why everything runs in Grainy Film

Grain only exists in the camera's ART Grainy Film pipeline; the plugin reuses that grain generator
instead of making its own. It turns the colour back on in Grainy Film (stock Grainy Film is black and
white) and replaces its colour table, tone curve and grain settings with the recipe's. Grain size and
split toning also only work there. In the normal picture modes the recipe's colours and tone curve
still apply (to Muted), but without grain.

## Setup

1. Install the fenykl loader on the camera as described in the [README](../README.md) (firmware 1.4
   only).
2. Build the main plugin (see *Building* below) and copy `FENYKL.BIN` to the card root.
3. In MENU > Custom menu > **L. Fenykl**, tab Look:
   - **Fn button** = `NextRecipe` (takes effect after the next power-on)
   - **Start mode** = `FilmMode`
   - **Auto update** = `On`
   - **Name in EXIF** = `On` (optional)
4. Switch the camera off and on. Then MENU > Custom menu > B > Button Function: put **Next recipe**
   on a button (e.g. Fn2).
5. Mode dial on P (or A/S/M). The picture mode shows ART 5 (Grainy Film I) and the image is in colour.
   Press the button to step through the recipes.

To go back to normal photos, set *Start mode* to `Off` and pick a picture mode yourself, or press
the button until **Stock**.

### All Look options

| Option | Values | Notes |
|---|---|---|
| Muted look | Stock, Test, ClassicChrome, ClassicNeg, Provia, Astia, Velvia, ProNegStd, Eterna, RealaAce, EternaBB, Acros, AcrosYe, AcrosR, AcrosG, Monochrome, Leiter | colour table + tone curve (also in picture mode Muted) |
| Grain | Off, None, Weak, Strong, Heavy | None = colour without grain |
| Grain size | Off, x1.5, x2, x3 | coarser grain |
| Tint | Off, Look, Test | split toning per look; Test is deliberately strong |
| Vignette | Stock, Off, Soft, Strong, Heavy | works in ART Pin Hole only, not in Grainy Film (see below) |
| Fn button | NextLook, Screenshot, NextRecipe | applies after the next power-on |
| Start mode | Off, FilmMode | |
| Auto update | Off, On | |
| Name in EXIF | Off, On | |
| Film roll | Off, 12, 24, 36 | frame counter, one recipe per roll |
| Roll frame | 0..99 | the counter; 0 = rewind |
| Trap focus (Focus tab) | Off, Show, Shoot | green TRAP tag when focus is reached (MF); Shoot also takes the photo (untested on the camera) |
| Trap sens (Focus tab) | Low, Mid, High | rise in contrast needed |
| Recipe name (HUD tab) | Brief, Always, Off | |

## Building

The plugin needs two generated headers that contain data from your own firmware files, so they are
not in this repository and no prebuilt `FENYKL.BIN` is published:

- `sdk/projects/main/look_recipes.h`: the 12-colour table template (from the PEN-F firmware 3101
  file), the Muted tone curve of the E-M10 II 1.4 and the fitted recipe coefficients;
- `sdk/projects/main/look_tint.h`: the split-toning curves.

They are generated by the lab (`python -m e120_lab.export_look_header` and
`python -m e120_lab.tone_tint_model`); see the lab's README for the inputs (your own firmware files,
the official Fujifilm LUTs you download yourself, and reference RAWs). Both files are in
`.gitignore`: never commit them. Then build as usual:

```sh
uv run fenykl plugin build sdk/projects/main
uv run fenykl payload info sdk/projects/main/build/em10ii/FENYKL.BIN   # must end with "loader accepts"
```

The simulator tests (`uv run pytest tests/test_sim.py tests/test_hud_sim.py`) run without them,
except `main_look` and `main_refresh`, which include `main_look.c` and so need `look_recipes.h`.

## Known limits

- **Vignette:** Grainy Film never builds its vignette mask for a photo (the camera only does that for
  the Pin Hole filter), so the *Vignette* option has no effect in film mode and every recipe leaves it
  on Stock. The dark corners you may see come from the lens wide open; the more contrasty recipes make
  them look stronger. Stop down (A mode, f/2.8–4) if they bother you.
- **Preview lag:** after a fast series of presses the live view can take up to ~2 s to show the new
  recipe. Photos are always right (see above).
- **EXIF name in other modes:** the Artist field names the selected look even in modes where it does
  not apply (e.g. ART Pin Hole).
- **Film roll counting** is not yet checked on the camera. A frame is counted when the camera takes
  an image buffer for a new photo. Not counted: screenshots and movies. Known gaps: in a fast burst a
  frame can now and then be missed, and with pre-capture every frame it held is counted, also those
  it throws away.
- **Trap focus** is not yet checked on the camera, and its thresholds come from the focus meter's
  camera runs, not from trap tests. The HUD now uses all 8 elements the library allows.
- **Trap focus `Shoot` has never run on the camera.** It is built from static analysis of the
  firmware (the half press is key code 0x100) and simulator tests; only the full-press path is the
  one pre-capture already uses on the camera. The shutter lag adds to the trigger's own delay (it
  fires a frame after the best focus), so a fast subject may be past focus in the photo. Use single
  drive: in sequential drive the full press is held until the exposure begins and may give more than
  one frame; with the self-timer the timer starts instead. The first camera run must check: no stuck
  shutter state (half press shown or AF/exposure locked after a shot, the real button working
  normally), exactly one photo per trigger, and the log lines `release: still #n ...` and
  `trap: shoot #n` matching the photos, with no `no still`, `refused` or `failed` lines.
- Only the E-M10 Mark II with firmware 1.4.

## Credits

- [fenykl](https://github.com/atx/fenykl) by Josef Gajdusek: the loader, SDK and main plugin this
  builds on (MIT).
- [oly_fw_analysis](https://github.com/fishcu/oly_fw_analysis) by fishcu: the Olympus firmware
  research the lab started from.
- The looks are fitted against Fujifilm's published F-Log2 LUTs; no Fujifilm data is included.
  Fujifilm, film simulation names and the film names above belong to their owners; this project is
  not affiliated with them.
- Built with a lot of help from Claude (Anthropic).
