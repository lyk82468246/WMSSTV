# Host Toolchain Detection Report

Detected on Windows host for `WMSSTV` Milestone 1.

## 1. Visual Studio 2008 (VC++ 9.0)

- **Install Root**: `C:\Program Files (x86)\Microsoft Visual Studio 9.0`
- **Edition**: Visual Studio 2008 Professional Edition (CHS, RTM)
- **Key Binaries**:

| Tool | Absolute Path | Version |
| :--- | :--- | :--- |
| x86 C/C++ Compiler | `C:\Program Files (x86)\Microsoft Visual Studio 9.0\VC\bin\cl.exe` | `15.00.21022.08` |
| x86 Linker | `C:\Program Files (x86)\Microsoft Visual Studio 9.0\VC\bin\link.exe` | `9.00.21022.08` |
| ARM Cross Compiler | `C:\Program Files (x86)\Microsoft Visual Studio 9.0\VC\ce\bin\x86_arm\cl.exe` | `15.00.20720` (for ARM) |
| ARM Macro Assembler | `C:\Program Files (x86)\Microsoft Visual Studio 9.0\VC\ce\bin\x86_arm\armasm.exe` | `15.00.20720` |
| ARM Linker | `C:\Program Files (x86)\Microsoft Visual Studio 9.0\VC\ce\bin\x86_arm\link.exe` | `9.00.20720` |
| Solution Builder (`devenv.com`) | `C:\Program Files (x86)\Microsoft Visual Studio 9.0\Common7\IDE\devenv.com` | `9.00.21022.8` |
| Project Builder (`vcbuild.exe`) | `C:\Program Files (x86)\Microsoft Visual Studio 9.0\VC\vcpackages\vcbuild.exe` | `9.00.21022.8` |
| COFF/PE Dumper (`dumpbin.exe`) | `C:\Program Files (x86)\Microsoft Visual Studio 9.0\VC\bin\dumpbin.exe` | `9.00.21022.08` |
| NMAKE | `C:\Program Files (x86)\Microsoft Visual Studio 9.0\VC\bin\nmake.exe` | `9.00.21022.08` |
| CAB Packager (`cabwiz.exe`) | `C:\Program Files (x86)\Microsoft Visual Studio 9.0\SmartDevices\SDK\SDKTools\cabwiz.exe` | `4.0.4332.0` |
| Resource Compiler (`rc.exe`) | `C:\Program Files\Microsoft SDKs\Windows\v6.0A\Bin\rc.exe` | `6.0.5724.0` |

- **VC CE CRT / Headers / Libraries**:
  - Headers: `C:\Program Files (x86)\Microsoft Visual Studio 9.0\VC\ce\include`
  - Libraries (ARMV4I): `C:\Program Files (x86)\Microsoft Visual Studio 9.0\VC\ce\lib\armv4i` (`libcmt.lib`, `libcpmt.lib`, etc.)

## 2. Windows Mobile & Windows CE SDKs

### Windows Mobile 6 Professional SDK (Primary Smart Device Target)
- **Root**: `C:\Program Files (x86)\Windows Mobile 6 SDK\PocketPC`
- **Include (ARMV4I)**: `C:\Program Files (x86)\Windows Mobile 6 SDK\PocketPC\Include\Armv4i`
- **Lib (ARMV4I)**: `C:\Program Files (x86)\Windows Mobile 6 SDK\PocketPC\Lib\Armv4i`
- **VS2008 Platform Name**: `Windows Mobile 6 Professional SDK (ARMV4I)`
- **Bonus Tools**: Resolution Aware tools (`hidpi.res`, `res2exe.exe`), Device Emulators (QVGA/VGA/Square, WM 6.0 & 6.5 DTK).

### Windows CE 5.0 Standard SDK (`STANDARDSDK_500`)
- **Root**: `C:\Program Files (x86)\Windows CE Tools\wce500\STANDARDSDK_500`
- **Include (ARMV4I)**: `C:\Program Files (x86)\Windows CE Tools\wce500\STANDARDSDK_500\Include\Armv4i`
- **Lib (ARMV4I)**: `C:\Program Files (x86)\Windows CE Tools\wce500\STANDARDSDK_500\Lib\ARMV4I`
- **Note**: Available as a cross-check reference; main ARM builds use WM6 Professional SDK with `/SUBSYSTEM:WINDOWSCE,5.00` and zero static `aygshell.lib` imports so one binary runs across CE 5.0, WM 5.0, and WM 6.x.

## 3. CeGCC (Optional, for Future Accelerated DSP Plugins)

- **WSL2**: Installed (`Ubuntu`, WSL version 2, Running).
- **Cygwin**: Not installed (`cygpath` not found).
- **`arm-mingw32ce-gcc` (CeGCC)**: **Installed** at `/opt/cegcc/bin/arm-mingw32ce-gcc` (`GCC 9.3.0`, not in default `PATH`; auto-discovered by `scripts/build_plugins_cegcc.sh`).
- **Build verification**: Successfully builds `build/out/ARMV4I/Release/wmsstv_dsp_armv7.dll` (`9,216 B`, `-march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=softfp -mword-relocations -static-libgcc`, subsystem `5.00`, imports `COREDLL.dll` only, 0 `d16-d31` uses).
