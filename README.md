# Reverie

Reverie is a screen saver for Windows. It shows the idle animations of [Cortex](https://github.com/namzug16/cortex), with the same settings.

- Ten animations, "shuffle" (a different one each time) and "off"
- One accent color, with a live preview
- One window for each display, 30 frames for each second
- No background program. Windows starts Reverie when there is no input

Reverie is built with Blood (unofficial). It is not a product of the Blood project.

## Use

1. Build Reverie. Refer to [Build](#build).
2. Install it: `powershell -ExecutionPolicy Bypass -File scripts\install.ps1`
3. Open "Reverie" from the Start menu or the search bar. This opens the settings.
4. Select an animation and an accent color. Reverie saves each change immediately.
5. Set "use reverie as the screen saver" to on.

The installed program is in `%LOCALAPPDATA%\Programs\Reverie`.

Move the pointer, click or press a key to stop the animation.

"shuffle" selects one animation at each start. After 6 hours, Reverie starts a new picture, and "shuffle" then selects again.

## Limits

- Windows does not start a screen saver while an application keeps the display on, for example a video player.
- Reverie does not show on the sign-in screen.
- Reverie does not change the Windows option "On resume, display logon screen".

## Files

| File | Contents |
|---|---|
| `%APPDATA%\Reverie\config.json` | Your animation and accent color. The names are the same as in Cortex |
| `config.json.bad` | A damaged file. Reverie keeps it and uses the defaults |

Windows keeps the start time and the path of the screen saver.

## Build

You must have:

- Blood 0.0.25
- LLVM (Clang 19 or later), with its `bin` folder in `PATH` for the tests
- Visual Studio Build Tools with "Desktop development with C++" and a Windows 10 or 11 SDK

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build.ps1
powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -Test
```

`-Test` also runs all tests. It draws each animation on the GPU and puts the pictures in `out\pictures`.

After a build, close Reverie and run `scripts\install.ps1` again to update the installed program.

## Change or add an animation

The animations are in `shaders/animations.hlsl`. To change one, edit its function and build.

To add one:

1. Write a function in `shaders/animations.hlsl` with the same parameters as the others.
2. Add its name to the end of `PIXEL_SHADER_CODE` in `shim/reverie_shim.c`. "shuffle" always has the number after the last one.
3. Add it to `IdleAnimation` and `shim_number` in `src/model.blood`. Increase the number of `Shuffle`.
4. Add its label to `ANIMATIONS` in `src/settings_view.blood`.

To copy an animation from Cortex, change these parts of the Metal code:

| Metal | HLSL |
|---|---|
| `mix`, `fract` | `lerp`, `frac` |
| `matrix * vector` | `times(matrix, vector)` |
| Variables with the name `line` or `point` | A different name. HLSL reserves these |

## Parts

| Path | Function |
|---|---|
| `src/` | The program in Blood: start mode, settings, configuration |
| `shim/` | The Windows functions in C: windows, Direct3D 11, registry |
| `shaders/` | The animations |

## Uninstall

1. Open the settings and set "use reverie as the screen saver" to off.
2. Delete `%LOCALAPPDATA%\Programs\Reverie`, `%APPDATA%\Reverie` and the "Reverie" shortcut in the Start menu.
