# DXVK-Sarek for Eschalon on macOS

DXVK-Sarek/D7VK changes for running **Eschalon: Book I** through CrossOver on Apple Silicon.

The source is based on [pythonlover02/DXVK-Sarek](https://github.com/pythonlover02/DXVK-Sarek), revision [`0c0e8f6f`](https://github.com/pythonlover02/DXVK-Sarek/commit/0c0e8f6f62c7cb37dbf5d38413517efa00c08fef) (`v1.14.1`). The upstream history is preserved in this repository.

## Changes for Book I

- DDraw/D3D9 fullscreen fallback for CrossOver, including borderless presentation and handling unsupported display-mode switches.
- An 800×600, 32-bit, 60 Hz display-mode fallback when the host does not expose that mode.
- Render-target description and surface-copy bounds fixes for D3D7.
- Buffer batching, read-only mapping retention, managed host-memory import and early implicit flush work.

## Working configuration

Use the game's DirectX renderer in 32-bit mode, with Full Screen and 60 Hz selected.

The tested bottle uses:

- `CX_GRAPHICS_BACKEND=d3dmetal`
- `WINEMSYNC=1`
- `DXVK_MANAGED_HOST_IMPORT=1`
- `EmulateModeset=N`

The game's `dxvk.conf` contains:

```
ddraw.emulateFullscreen = True
d3d9.emulateFullscreen = True
```

## Build the 32-bit DLLs

A macOS build requires Meson, Ninja, MinGW-w64 and glslang. From the repository root:

```
git submodule update --init --recursive
meson setup build --cross-file build-win32.txt --buildtype release
ninja -C build src/d3d9/d3d9.dll src/ddraw/ddraw.dll
```

Outputs:

- `build/src/ddraw/ddraw.dll`
- `build/src/d3d9/d3d9.dll`

## Reference binaries

SHA-256 hashes of the installed binaries from the user-tested iteration with working fullscreen and no button delays:

- `ddraw.dll`: `976429a1d875bd437aa1b6899090085f92e1a6afb92dcebf6e8452ef254dacd1`
- `d3d9.dll`: `f9ea12295b3fba90098c56279ea26b345b7d92b5970718b7971208196b00e4c5`

Fresh builds can have different hashes because of compiler and linker settings. Test rebuilt binaries in a separate A/B gameplay run before replacing the reference DLLs.

Diagnostic code remains in the source but is inactive unless its environment switches are explicitly enabled. Removing it is not a behavior-preserving cleanup and also requires a separate A/B gameplay test.

## Upstream documentation and license

The original DXVK-Sarek documentation is preserved in [docs/DXVK-Sarek.md](docs/DXVK-Sarek.md). Licensing and attribution are in [LICENSE](LICENSE).
