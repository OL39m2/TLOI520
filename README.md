# TLOI520

A Windows x64 `winmm.dll` proxy and Direct3D 12 compatibility layer for *The Last of Us Part II Remastered*. It allows the game to boot and run on end-of-life Intel Gen9 integrated GPUs (tested on Intel HD Graphics 520, driver `31.0.101.2115`) without modifying any game binaries or data files on disk.

**Demo video:**
[![TLOI520 Demo](https://img.youtube.com/vi/S1rG_Z7z6Bg/maxresdefault.jpg)](https://www.youtube.com/watch?v=S1rG_Z7z6Bg)

## Target Game
This project targets the PC version of *The Last of Us Part II Remastered* (Nixxes Software / Naughty Dog), tested on build `v1.0.10402.1014`. On Skylake-era Intel Windows drivers (`31.0.101.21xx`, end-of-life December 2022), the unmodified game fails to start or crashes during loading because the driver caps at Shader Model 6.5, rejects typed format casting, and hits driver faults under multithreaded D3D12 calls.

## Contents
- `main.cpp`: C++ source code for the `winmm.dll` proxy and D3D12/DXGI MinHook hooks
- `winmm_fwd.h`: Header containing the 180 PE export forwarders pointing to `\\.\GLOBALROOT\SystemRoot\System32\winmm.dll`
- `mh/`: Bundled MinHook library files (including its original README and BSD 2-Clause license)
- Prebuilt `winmm.dll` (x64 Release binary)
- Runtime fallback shader compilation using Windows `d3dcompiler_47.dll`
- Error-only logger (`dx12_err.txt`, writes to disk only when an error or device removal occurs)

## Build Notes
The `winmm.dll` included here was compiled in a new Visual Studio DLL project targeting `x64` Release. Inside `DllMain`, `GetModuleFileNameW` is checked so that hooks only activate inside `tlou-ii.exe` and `tlou-ii-l.exe`, while `launcher.exe` passes `winmm.dll` calls straight through to Windows.

No changes were made to the original game executables, PSO files, or game archives. All feature checks, shader fallbacks, format conversions, and thread locks are applied in memory at runtime.

## Dependencies
The following components and SDKs are used by this project:

| Library / Component | Version | Source / Method | Notes |
| :--- | :--- | :--- | :--- |
| MinHook | x64 | Bundled in `mh/` | Used for API and vtable hooking |
| Windows SDK | 10.0 | Included with Visual Studio | Provides `d3d12.h` and `dxgi1_6.h` |
| `d3dcompiler_47.dll` | System (Windows 10) | Loaded at runtime | Compiles minimal SM 5.0 fallback shaders (`cs_5_0`, `vs_5_0`, `ps_5_0`) |
| `System32\winmm.dll` | Windows 10 (`19045`) | PE export forwarding | 180 exports forwarded via `GLOBALROOT` linker pragmas |
| `d3d12.dll` / `dxgi.dll` | System + Game Agility SDK | Hooked at runtime | Device, queue, view, resource, and swapchain hooks |

## Build Steps
1. Create a new Dynamic-Link Library (DLL) C++ project in Visual Studio.
2. Set Target Name to `winmm` under Configuration Properties -> General.
3. Set the configuration to `Release` and platform to `x64`.
4. Under C/C++ -> Precompiled Headers, set Precompiled Header to `Not Using Precompiled Headers` (needed if compiling MinHook `.c` files directly).
5. Configure Additional Include Directories and Additional Library Directories / Additional Dependencies for MinHook (or add MinHook's `src/` files directly to the project).
6. Under C/C++ -> Code Generation, set Runtime Library to `Multi-threaded (/MT)` to avoid external VC++ runtime dependencies.
7. Include the 180 `#pragma comment(linker, "/EXPORT:...")` lines forwarding `winmm` exports to `\\.\GLOBALROOT\SystemRoot\System32\winmm.dll`.
8. Build in `Release | x64` to generate `winmm.dll`.
9. Verify the output architecture (`8664 machine (x64)`) and forwarded exports using `dumpbin`:
   ```cmd
   dumpbin /HEADERS winmm.dll | findstr "machine"
   dumpbin /EXPORTS winmm.dll
   ```

## Notes on the Build
- The build was performed with Visual Studio 2026 (version 18.12.12412.261) (PE Dumper version `14.52.37029.0`).
- D3D12 interfaces and `d3dcompiler_47.dll` are resolved dynamically at runtime (`GetModuleHandleW`, `LoadLibraryW`, `GetProcAddress`), so static imports remain limited to `KERNEL32.dll`.

## How It Works
The proxy handles four separate failures seen on Intel HD Graphics 520 (`31.0.101.2115`):

| Hooked Target | VTable / Export | What It Does | Why It Is Needed |
| :--- | :--- | :--- | :--- |
| `LoadLibraryExW` | `kernelbase.dll` | Watches for `d3d12.dll` and `dxgi.dll` loads | Installs hooks as soon as the DLLs are loaded |
| `D3D12CreateDevice` | `d3d12.dll` | Falls back from `12_0+` to `11_1`/`11_0` if creation fails, then hooks `ID3D12Device` | Keeps device creation from failing on startup |
| `CheckFeatureSupport` | `ID3D12Device[13]` | Reports `D3D_FEATURE_LEVEL_12_1` and the requested `D3D_SHADER_MODEL` | Passes `12_0` and SM `6_6`/`6_8` checks on a SM `6_5` driver |
| `CreateComputePipelineState` / `CreateGraphicsPipelineState` | `ID3D12Device[11]`, `[10]` | Replaces failed shaders with empty `cs_5_0`/`vs_5_0`/`ps_5_0` shaders compiled via `d3dcompiler_47.dll` | Prevents `0x80070057` failures from triggering `0x80000003` breakpoints |
| `CreateCommittedResource` / `CreatePlacedResource` / `CreateReservedResource` | `ID3D12Device[27]`, `[29]`, `[30]` | Converts `D32_FLOAT_S8X24_UINT`, `D32_FLOAT`, `D24_UNORM_S8_UINT`, and `D16_UNORM` to typeless formats when SRV usage is allowed | Driver rejects creating SRVs on fully typed depth formats |
| `CreateDepthStencilView` / `CreateShaderResourceView` | `ID3D12Device[21]`, `[18]` | Fills in missing DSV/SRV descriptors for converted typeless resources, and matches `BC1`/`BC2`/`BC3`/`BC7` SRV formats to the resource format | Prevents `DXGI_ERROR_INVALID_CALL` (`0x887A0001`) during view creation |
| `CreateCommandQueue` / `ExecuteCommandLists` / `Present` and selected `ID3D12Device` calls | `ID3D12Device[8..14, 17..24, 27..30, 34..36]`, `CommandQueue[10]`, `IDXGISwapChain[8]` | Wraps calls under a single `CRITICAL_SECTION` (`gApi`) | Stops concurrent calls from crashing the driver with `0x887A0001` |

## Usage
1. Copy `winmm.dll` into the game folder next to `tlou-ii.exe` and `launcher.exe`.
2. On dual-core CPUs or non-NVMe drives, rename `dstorage.dll` and `dstoragecore.dll` in the game folder to `dstorage.dll.bak` and `dstoragecore.dll.bak` so the game falls back to standard Windows file I/O instead of stalling during asset streaming.
3. Launch the game via `launcher.exe` (or pass `-nolauncher` in Steam launch options).
4. Set Display Mode to Windowed, Upscaling to AMD FSR (Ultra Performance), and graphics options to Low / Off.

### Registry Settings
Graphics settings are saved under `HKCU\Software\Naughty Dog\The Last of Us Part II\Graphics`. The following PowerShell commands can be run before starting the game:

```powershell
$p = "HKCU:\Software\Naughty Dog\The Last of Us Part II\Graphics"
Set-ItemProperty $p -Name "DisableDriverWarn" -Value 1
Set-ItemProperty $p -Name "WindowWidth" -Value 512
Set-ItemProperty $p -Name "WindowHeight" -Value 384
Set-ItemProperty $p -Name "UserWindowWidth" -Value 512
Set-ItemProperty $p -Name "UserWindowHeight" -Value 384
Set-ItemProperty $p -Name "MotionBlurQuality" -Value 0
Set-ItemProperty $p -Name "FilmGrainStrength" -Value 0
Set-ItemProperty $p -Name "Sharpness" -Value 0
Set-ItemProperty $p -Name "FramerateCap" -Value 30000
```

Note: The setup was tested stably at `512x384` Windowed (`170x102` internal render resolution with FSR Ultra Performance). Lower custom sizes such as `360x216` were not tested with the final build of `winmm.dll`.

## Test Results
- **Test System:** HP EliteBook 840 G3, Intel Core i5-6300U (2C/4T, 15W TDP), Intel HD Graphics 520 (`31.0.101.2115`), 16GB Dual-Channel RAM, Windows 10 Pro 22H2 (`19045.2728`), External SATA SSD (`Lite-On LCS-128M6S-HP`) via USB 3.1 enclosure
- **Game Build & Settings:** `v1.0.10402.1014`, Windowed `512x384`, FSR Ultra Performance, all graphics settings on Low/Off, `dstorage.dll` disabled
- **Without `winmm.dll`:** Refuses to start (Feature Level `12_0` / SM `6_6` check). Spoofing capabilities alone crashes at `0x80070057` / `0x80000003`. Swapping shaders without format and concurrency fixes crashes at `0x887A0001`.
- **With `winmm.dll` + SSD:** Ran for 5+ hours continuously without crashes, reaching ~21–23 FPS in menu and ~8–17 FPS during gameplay. (Running from a 5400 RPM HDD caused severe streaming stalls and long load times.)

## Known Issues
- **Red-and-Black Lighting:** Even on the latest official driver available for Intel HD Graphics 520 (`31.0.101.2115`), in-game lighting renders red and shadows render black while menus and UI elements render normally. This is a known Intel Windows driver shader compilation bug in *The Last of Us Part II Remastered* (also seen on unmodified Intel Iris Xe GPUs, as integrated Intel GPUs are below the game's minimum requirements and officially unsupported). Intel resolved this rendering bug in newer `32.0.101.7088+` driver releases for 11th-Gen and newer GPUs, which do not support 6th-Gen Skylake hardware (`31.0.101.2115` reached end-of-life in December 2022). As a workaround, enabling **Options -> Accessibility -> High Contrast Display** (with a toggle shortcut bound under **Alternate Controls**) makes characters, enemies, and interactive items clearly visible during gameplay.
<img width="4012" height="2117" alt="Tlou2cutscene10" src="https://github.com/user-attachments/assets/ae5fe690-215e-4f1e-a51d-e7f8e300be48" />

- **Disabled Compute Shaders:** 15 SM 6.6+ compute shaders that fail during initialization are replaced with empty `cs_5_0` shaders, so their compute outputs do not run.
- **Single-Thread Lock:** Serializing D3D12 device, queue, and `Present` calls under `gApi` avoids `0x887A0001` crashes on HD 520, at the cost of disabling CPU-side multithreaded D3D12 submission.
- **Build Scope:** Tested only on build `v1.0.10402.1014`. Other game updates or GPUs may behave differently.

## Notes
- This project is experimental and intended for testing on unsupported Intel HD 520 hardware.
- Do not place a blocking GPU fence (`WaitForSingleObject`) inside `ExecuteCommandLists` while holding `gApi`. Cross-queue dependencies will cause 5–15 second `WAIT_TIMEOUT` (`0x102`) freezes and eventual device removal.

## License
Copyright © 2026 OL39m2

This project's source code (`main.cpp` and `winmm_fwd.h`) is licensed under the GNU General Public License v3.0 (GPLv3). See the `LICENSE` file for full license terms.

### Third-Party Licenses & Compatibility
- **MinHook** (including portions of Hacker Disassembler Engine 64 C) is licensed under the BSD 2-Clause License (Copyright © 2009–2017 Tsuda Kageyu; HDE64 Copyright © 2008–2009 Vyacheslav Patkov). BSD 2-Clause is GPL-compatible and places no conflict with GPLv3 as long as the original copyright and license notices are retained (see the license file inside `mh/`).
- **Windows SDK (`d3d12.h`, `dxgi1_6.h`) / `d3dcompiler_47.dll` / system `winmm.dll`** are standard OS system libraries and are exempt under Section 1 of the GPLv3.

## The Last of Us Part II Remastered
*The Last of Us Part II Remastered* is developed by Naughty Dog and Nixxes Software and published by Sony Interactive Entertainment. This repository contains only the `winmm.dll` compatibility layer and includes no game files or assets.
