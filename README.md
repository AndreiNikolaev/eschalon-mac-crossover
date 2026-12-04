# DXVK-Sarek for Eschalon on macOS

DXVK-Sarek/D7VK changes for running **Eschalon: Books I, II and III** through CrossOver on Apple Silicon.

The source is based on [pythonlover02/DXVK-Sarek](https://github.com/pythonlover02/DXVK-Sarek), revision [`0c0e8f6f`](https://github.com/pythonlover02/DXVK-Sarek/commit/0c0e8f6f62c7cb37dbf5d38413517efa00c08fef) (`v1.14.1`). The upstream history is preserved in this repository.

## Download and install

The [latest release](https://github.com/AndreiNikolaev/eschalon-mac-crossover/releases/latest) contains prebuilt 32-bit DLLs, `dxvk.conf`, the license and a graphical `Install Eschalon.command` installer. Double-click the installer to select the bottle and games, create backups and register the DLLs. See the [installation guide](packaging/README.md) for the optional manual procedure and bottle configuration. Book III requires the same `native,builtin` per-application overrides as Books I and II.

## Changes for Books I–III

- DDraw/D3D9 fullscreen fallback for CrossOver, including borderless presentation and handling unsupported display-mode switches.
- Resolution-independent mode handling: common 800×600 and 1024×768 discovery hints, plus the exact dimensions requested by filtered enumeration and `SetDisplayMode`.
- Correct fullscreen restoration: topmost borderless windows recover their desktop bounds instead of being resized to the back buffer.
- Default presentation uses the actual Vulkan swapchain extent when it differs from the window's logical size. Custom destination rectangles remain unchanged.
- Minimized and occluded windows skip `Present`, preventing DXVK queue waits from hanging the start screen or game after focus loss.
- Render-target description and surface-copy bounds fixes for D3D7.
- Lost-surface handling that defers invalid readbacks and completes queued rendering before rejecting a flip, preventing unbounded command-queue growth in Book I.
- Buffer batching, read-only mapping retention, managed host-memory import and early implicit flush work.

## Input-delay and CPU-stall fixes

Book I's start screen and menus issue many small user-pointer draws and managed-surface operations. The following changes target the resulting CPU and driver stalls; they do not change the game's input handling.

- **DrawPrimitiveUP batching:** combines compatible user-pointer draw calls into bounded batches instead of submitting each one separately. Strips and fans are expanded into independent primitives so primitive order and winding are preserved. This reduces command-submission and render-pass overhead. Enabled by default; set `DXVK_BATCH_UP_DRAWS=0` to disable it for an A/B test.
- **Early implicit flush for D3D7:** dispatches queued work at existing `EndScene` and render-target boundaries without bypassing the command-stream queue or changing draw/readback ordering. This shortens the time queued rendering can wait before presentation. Enabled by default; set `DXVK_EARLY_IMPLICIT_FLUSH=0` to disable it.
- **Read-only mapping retention:** keeps existing managed-texture mapping buffers available for reuse across compatible read-only locks instead of repeatedly releasing and recreating them. This avoids repeated allocation and mapping work on surface-heavy UI paths.
- **Managed host-memory import on MoltenVK:** imports host allocations for managed-texture buffers to reduce allocation and mapping overhead. If host import is unavailable or fails, the code falls back to the regular DXVK allocator. Enable it with `DXVK_MANAGED_HOST_IMPORT=1`; this is part of the tested configuration below.

The useful regression checks are the start screen, New Game/Load Game buttons, focus loss and fullscreen minimize/restore transitions. Any binary replacement or diagnostic cleanup should be tested separately from fullscreen changes.

## Working configuration

Use the game's DirectX renderer in 32-bit mode, with Full Screen and 60 Hz selected. **For Books II and III, select DirectX 7, not DirectX 9.** The DirectX 9 renderer is not currently recommended for these books under CrossOver; in Book II its fullscreen output can stop updating during gameplay.

The tested resolutions are 800×600 for Book I and 1024×768 for Book II; the fullscreen restoration and presentation fixes are not limited to those dimensions.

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

Diagnostic code remains in the source but is inactive unless its environment switches are explicitly enabled. Removing it is not a behavior-preserving cleanup and also requires a separate A/B gameplay test.

## Upstream documentation and license

The original DXVK-Sarek documentation is preserved in [docs/DXVK-Sarek.md](docs/DXVK-Sarek.md). Licensing and attribution are in [LICENSE](LICENSE).
