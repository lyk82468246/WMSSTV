# Third-Party Notices

This project (`WMSSTV`) is licensed under the **GNU General Public License v2.0 (GPLv2)** (see [LICENSE](LICENSE)), inherited from PocketDigi.

The following upstream and third-party components are included or vendored in this repository:

## 1. PocketDigi 1.0.12
- **Path**: `upstream/pocketdigi-1.0.12/` (verbatim upstream archive) and adapted sources under `src/`
- **Upstream**: https://sourceforge.net/projects/pocketdigi/files/pocketdigi/1.0.12/PocketDigi-1.12-src.zip
- **Author**: Vojtech Bubnik (OK1IAK), derived from gMFSK by Tomi Manninen (OH2BNS), with contributions from KD8ATU, F6CTE, DL9RDZ, SP9VRC, and others (see `upstream/pocketdigi-1.0.12/AUTHORS.txt`).
- **License**: GNU General Public License v2.0 (GPLv2) — see `upstream/pocketdigi-1.0.12/COPYING.txt`.
- **Embedded sub-components inside PocketDigi**:
  - `kiss_fft` (BSD-style, Mark Borgerding)
  - `resample` (Julius O. Smith III / Dominic Mazzoni, LGPL)
  - `olivia` (Pawel Jalocha SP9VRC, GPL)

## 2. PicoSSTV (`sstv_library`)
- **Path**: `third_party/PicoSSTV/`
- **Upstream**: https://github.com/dawsonjon/PicoSSTV (commit `d8bcaa73893b7ff1e663a811b3cc78fdcfdfd316`)
- **Author**: Jonathan Dawson (`dawsonjon`)
- **License**: MIT License — see `third_party/PicoSSTV/LICENSE`.
- **Role**: Reference fixed-point/embedded SSTV encoder/decoder and half-band/CORDIC algorithms for Milestone 2+.

## 3. stb (`stb_image.h`, `stb_image_write.h`)
- **Path**: `third_party/stb/`
- **Upstream**: https://github.com/nothings/stb (`master` branch snapshot)
- **Author**: Sean Barrett and contributors
- **License**: Dual-licensed under MIT License or Public Domain (Unlicense) — see `third_party/stb/LICENSE`.
- **Role**: Lightweight image decoding/encoding (PNG/BMP/JPG) for SSTV TX/RX image I/O in Milestone 2+, avoiding static links to `imaging.lib` on Windows CE/Mobile.
