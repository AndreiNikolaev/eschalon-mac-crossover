# DXVK-Sarek for Eschalon I–III — installation

This package contains custom 32-bit `ddraw.dll` and `d3d9.dll` builds for Eschalon: Book I, II and III running in CrossOver on Apple Silicon, plus the required `dxvk.conf`.

The package is based on DXVK-Sarek `v1.14.1`. It includes fullscreen fallback, resolution-independent window restoration, presentation fixes and input-delay work. It is intended for the D3DMetal backend described below.

## Package contents

- `ddraw.dll`
- `d3d9.dll`
- `dxvk.conf`
- `README.md`
- `LICENSE`
- `Install Eschalon.command`
- `Uninstall Eschalon.command`
- `installer-common.sh`

## Recommended: graphical installer

1. Close all Eschalon games.
2. Extract the ZIP archive.
3. Double-click `Install Eschalon.command`. If macOS blocks it, right-click the file and choose **Open**.
4. Select the CrossOver bottle and either one book or **All three books**.

The installer creates timestamped backups, copies the DLLs and `dxvk.conf`, registers the required `native,builtin` overrides and adds only missing environment values. Existing values are preserved. It does **not** change `EmulateModeset`.

To restore the original files, run `Uninstall Eschalon.command`, select the bottle, backup and games. DLL overrides and environment variables are intentionally left in place, so unrelated later bottle changes are not overwritten.

The manual steps below are an alternative for users who prefer not to run the installer.

## 1. Close the games

Close all Eschalon games before replacing their DLLs. Do not replace files while a game is running.

## 2. Back up and copy the files

Copy `ddraw.dll`, `d3d9.dll` and `dxvk.conf` into the installation directory of each game you want to run. Back up any existing files with those names first.

Default executable locations:

- Book I: `C:\GOG Games\Eschalon - Book I\Eschalon Book I.exe`
- Book II: `C:\GOG Games\Eschalon - Book II\Eschalon Book II.exe`
- Book III: `C:\GOG Games\Eschalon - Book III\eschalon_book_3.exe`

On the Mac, `C:` is the bottle's `drive_c` directory. For the tested bottle, the full host prefix is:

```
~/Library/Application Support/CrossOver/Bottles/Eschalon/drive_c
```

## 3. Enable native DLL loading

Each game needs `native,builtin` overrides for `d3d9` and `ddraw`. This is required for Book III as well; without its per-application override, Wine can load its built-in DLLs instead of the files copied into the game directory.

For the tested CrossOver installation and bottle, run these commands in Terminal:

```
export CX_BOTTLE="$HOME/Library/Application Support/CrossOver/Bottles/Eschalon"
export CX_WINE="/Applications/CrossOver.app/Contents/SharedSupport/CrossOver/bin/wine"

for exe in "Eschalon Book I.exe" "Eschalon Book II.exe" "eschalon_book_3.exe"; do
  for dll in d3d9 ddraw; do
    "$CX_WINE" reg add "HKEY_CURRENT_USER\\Software\\Wine\\AppDefaults\\$exe\\DllOverrides" /v "$dll" /d native,builtin /f
  done
done
```

If your bottle or CrossOver is installed elsewhere, adjust `CX_BOTTLE` and `CX_WINE` first.

To check Book III specifically:

```
"$CX_WINE" reg query 'HKEY_CURRENT_USER\Software\Wine\AppDefaults\eschalon_book_3.exe\DllOverrides'
```

Both `d3d9` and `ddraw` should report `native,builtin`.

## 4. Bottle configuration

The tested bottle uses these entries in the `[EnvironmentVariables]` section of `cxbottle.conf`:

```
"WINEMSYNC" = "1"
"CX_GRAPHICS_BACKEND" = "d3dmetal"
"DXVK_MANAGED_HOST_IMPORT" = "1"
```

It also has `EmulateModeset=N` under `HKEY_CURRENT_USER\Software\Wine\X11 Driver`. To set it from Terminal:

```
"$CX_WINE" reg add 'HKEY_CURRENT_USER\Software\Wine\X11 Driver' /v EmulateModeset /d N /f
```

Do not enable diagnostic environment switches for normal play. In particular, no `DXVK_LOG_*`, action-tracing or GPU-profiling options are required.

## 5. Launch the game

Select the DirectX renderer, 32-bit color depth, Full Screen and 60 Hz in the launch menu.

**Books II and III: select DirectX 7, not DirectX 9.** The DirectX 9 renderer is not currently supported for these books under CrossOver; in Book II its fullscreen output can stop updating during gameplay. The DirectX 7 path is the supported configuration for this release.

The tested fullscreen modes are 800×600 for Book I and 1024×768 for Book II. The fullscreen and presentation fixes use the requested mode and actual window/swapchain dimensions rather than relying on one fixed resolution.

For Book III, select DirectX 7 and the desired fullscreen mode after confirming that the native DLL overrides above are present.

## Rollback

Close the game and restore the backed-up DLLs and `dxvk.conf`. The `native,builtin` override can remain: if the native DLL is absent, Wine will fall back to its built-in version.

## Source

Source code and upstream attribution: https://github.com/AndreiNikolaev/eschalon-mac-crossover
