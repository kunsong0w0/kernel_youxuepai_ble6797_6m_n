# kernel_youxuepai_ble6797_6m_n

## About

Android/Linux kernel bring-up tree for the YOUXUEPAI (优学派) UMIX6
tablet, project `ble6797_6m_n`.

- Brand: YOUXUEPAI (优学派)
- Device/project: UMIX6 / ble6797_6m_n
- SoC: MediaTek MT6797 (Helio X27)
- Architecture: arm64
- Kernel: Linux 3.18.60

The tree keeps the full upstream Git history and adds UMIX6
board-specific bring-up work on top of a fixed upstream baseline.

## Upstream baseline

- Repository: `Siluxsept/kernel_shift_mt6797`
- Branch: `r11.1`
- Baseline commit: `2c987ae46044600cb421ef4961164ba9ff5c7eec`

The complete upstream Git history is preserved.  UMIX6 work is added on
top of that baseline; the initial bring-up consisted of 76 commits
(plus later release-housekeeping commits).

## Board-specific work

Restored, adapted, or added for the UMIX6 board in the current
source tree:

- P097PFGAH1 QXGA dual-DSI display (`drivers/misc/mediatek/lcm/p097pfgah1_qxga_dsi_vdo/`)
- DIO5632 bias control (same LCM directory)
- Elan KTF touchscreen (`drivers/input/touchscreen/mediatek/elan_ktf`, I2C4 0x10)
- GC5025GZ camera (`drivers/misc/mediatek/imgsensor/src/mt6797/gc5025gz_mipi_raw`)
- BMA250E accelerometer (`drivers/misc/mediatek/sensors-1.0/accelerometer/bma250e`)
- LTR559 light/proximity sensor (`drivers/misc/mediatek/sensors-1.0/alsps/ltr559`)
- Hall sensors (GPIO64/GPIO65 inputs in the board device tree)
- BQ24296 charging (`drivers/misc/mediatek/power/mt6797/bq24296.c`)
- In-kernel fuel gauge (factory boot-DTB values in the board device tree)
- TFA9890 SmartPA (`drivers/misc/mediatek/smartpa`, board device tree)
- GPS compatibility (MT3326 userspace interface, `drivers/misc/mediatek/connectivity/gps`)
- GPIO flashlight (board device-tree pinctrl)
- OTG/IDDIG host-role detection (board device tree)
- Android 7.1 ABI and display compatibility (ALPS030 HWC ioctls,
  gralloc-extra handle ABI, debugfs ABI, camera HAL sensor-info ABI)

## Current status

- Appended-DTB build layout and validation checklist are described in
  `arch/arm64/boot/dts/README.umix6` (recovery boot uses one complete
  device tree appended to `Image.gz`).
- Bring-up history in this repository records restore and fix work for
  battery calibration, battery temperature conversion, P097 suspend/
  resume and power sequencing, dual-DSI split, and several userspace
  ABI compatibility areas.
- For actual device runtime status beyond what this tree can prove,
  see the project/device-tree documentation.

## Building

The board defconfig is `ble6797_6m_n_defconfig` (in
`arch/arm64/configs/`).  A clean build was verified with an Android
AArch64 GCC 4.9 toolchain.  The legacy MediaTek DrvGen tooling calls
Python through the lower-case `python` make variable, so Python 2.7 is
required.

```sh
python --version
```

This should report Python 2.7.x.  If the default `python` is not
Python 2.7, point the lower-case `python` make variable at a Python
2.7 interpreter explicitly (without changing the system-wide Python):

```sh
export python="/path/to/python2.7"
```

The examples below use an out-of-tree `O=` build directory, which is
recommended.

```sh
export PATH="/path/to/aarch64-linux-android-4.9/bin:$PATH"
export ARCH=arm64
export CROSS_COMPILE=aarch64-linux-android-

make O=out ble6797_6m_n_defconfig
make O=out -j"$(nproc)"
```

No Clang, `CLANG_TRIPLE`, ARM32 GCC, `CROSS_COMPILE_ARM32`,
`KBUILD_PYTHON` or private build wrapper is needed.

A plain default `make` produces:

```text
out/arch/arm64/boot/Image
out/arch/arm64/boot/Image.gz
out/arch/arm64/boot/Image.gz-dtb
out/arch/arm64/boot/dts/ble6797_6m_n.dtb
```

`Image.gz-dtb` is `Image.gz` followed by the appended
`ble6797_6m_n.dtb`, as documented in `arch/arm64/boot/dts/README.umix6`.

`ble6797_6m_n_mt6797.dtb` is not produced: `ble6797_6m_n_mt6797.dts`
is the base device tree included by the main board DTS.  `odmdtbo.img`
is not produced because `CONFIG_MTK_DTBO_FEATURE` is not enabled.

`Android.mk` provides the MediaTek Android build-system integration
and is inherited from the upstream tree.

## Provenance

- The tree is based on `Siluxsept/kernel_shift_mt6797` branch `r11.1`
  (commit `2c987ae46044600cb421ef4961164ba9ff5c7eec`), with the full
  upstream Git history preserved.
- The P097PFGAH1 panel driver was recreated during bring-up from
  configuration and behavior observed in the stock kernel and LK, with
  the DIO5632 datasheet used to confirm register settings.
- An early pre-Git P097 implementation referenced the upstream
  `panel-innolux-p079zca.c` DRM panel driver; the implementation was
  subsequently substantially reworked for the MediaTek LCM framework
  and the UMIX6 board (GPIO wiring, DIO5632 control, power sequencing,
  dual-DSI split, suspend/resume, and related areas).
- Development notes: some bring-up and analysis work used AI coding
  assistants; all committed changes were reviewed by the project
  maintainer.

## Licensing and third-party material

See `COPYING` for the kernel license.  Individual third-party
components may carry their own copyright and licensing notices.

- Mali content under `drivers/gpu/arm` is inherited from the upstream
  tree and keeps its existing license notices.
- Goodix/Synaptics touch firmware arrays (e.g.
  `drivers/input/touchscreen/mediatek/GT9XX_hotknot_phone/` and
  `drivers/input/touchscreen/mediatek/synaptics_3320_50/`) are
  inherited from `kernel_shift_mt6797` r11.1.
- `DrvGen` / `DrvGen.exe`, `dtc_overlay`, and `mkimage` under
  `tools/` and `scripts/` are likewise inherited from r11.1.

No specific license is asserted here for those inherited binaries or
firmware arrays; they are retained as inherited from r11.1.

## Companion repositories

Related repositories:

- [Android device tree](https://github.com/kunsong0w0/android_device_youxuepai_ble6797_6m_n/tree/lineage-14.1)
- [Proprietary vendor tree](https://github.com/kunsong0w0/proprietary_vendor_youxuepai_ble6797_6m_n/tree/lineage-14.1)
