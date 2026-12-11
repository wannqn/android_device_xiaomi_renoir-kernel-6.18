# Linux 6.18 for Xiaomi Mi 11 Lite 5G (`renoir`, SM7350)

Kernel source for the **Xiaomi Mi 11 Lite 5G** (`renoir`, Snapdragon 780G,
SM7350 `shima`), bringing Qualcomm's SM7350 platform onto Android Common
Kernel 6.18.

| | |
|---|---|
| Device | Xiaomi Mi 11 Lite 5G (`renoir`, K9) |
| SoC | Qualcomm Snapdragon 780G (SM7350 / `shima`) |
| Version | Linux 6.18 |
| Base | ACK `android17-6.18`, with `android17-6.18-lts` merged in |
| Layout | GKI: generic code built in, SoC and board drivers as loadable modules |
| Config | `gki_defconfig` + `vendor/renoir.config` |
| Toolchain | Android Clang 22.0.2 (r596125), Rust 1.88.0, bindgen 0.72.1 |

## Repositories

| Repository | Contents |
|---|---|
| **android_device_xiaomi_renoir-kernel-6.18** (this one) | Core Linux 6.18 kernel, SM7350 (`shima`) SoC drivers, `vendor/renoir.config`, and `renoir/modules.load` |
| [android_device_xiaomi_renoir-kernel-6.18-modules](https://github.com/wannqn/android_device_xiaomi_renoir-kernel-6.18-modules) | Vendor and out-of-tree modules: display, GPU, audio, camera, CVP/Synx, video, QCA6490 Wi-Fi, data, securemsm, and board drivers |
| [android_device_xiaomi_renoir-kernel-6.18-devicetrees](https://github.com/wannqn/android_device_xiaomi_renoir-kernel-6.18-devicetrees) | SM7350 (`shima`) and `renoir` devicetrees (`shima.dtb`, `renoir-overlay.dtbo`) and port status |

## Key changes for `renoir` (SM7350 / `shima`)

**SoC & Platform**
- SM7350 (`shima`) SoC ID (`socinfo`), LLCC table, and PDC IRQ chip support
- SM7350 clock controllers (`gcc-shima`, `camcc-shima`, `dispcc-shima`, `gpucc-shima`, `videocc-shima`) and RPMh clock mappings
- SM7350 pinctrl (`pinctrl-shima`) and interconnect (`icc-shima`) drivers with DT bindings
- `vendor/renoir.config` and `renoir/modules.load`

**Memory, IOMMU & Peripherals**
- DMA-IOMMU, `msm_dma_iommu_mapping`, `of_iommu`, `qcom-io-pgtable-arm`, and `qcom_sg_ops` adaptations for SM7350
- PM8008 MFD/regulator, PCIe (`pci-msm`) & MHI host (`QCA6490`), SDHCI, and SLIMbus NGD controller adaptations

**Charging & Power**
- `qti_battery_charger`: built with Renoir's flags (`-DCONFIG_BQ2597X -DCONFIG_RENOIR_FOR_BUILD`) — fixes the `+1` `enum xm_property_id` ABI shift (`real_type`, `pd_verifed`, `input_suspend`, VDM auth), restores the `battery` thermal zone from QBG, fixes `charge_counter` scaling and `charge_control_limit` RW thermal levels, and matches `renoir` screen-off notification behavior

**GKI & Core**
- GKI KMI kept intact (KernelSU LKM compatible), BTF enabled
- Rust enabled for `ashmem` and Rust Binder (`binder.impl=rust`)
- Plain EAS + `schedutil` (WALT removed), fast PELT, `qcom_lpm` CPU & cluster LPM (`qcom-cpu-lpm` / `qcom-cluster-lpm-gov`)
- Updated `lib/lz4` (1.11.1) and `s2idle` / `arm-smmu` / `rpmh-rsc` / `hwkm` / `ice` / `ucsi` fixes for SM7350

## Building

Build with Android Clang `r596125` (`LLVM=1 LLVM_IAS=1`) and Rust `1.88.0`:

```sh
make O=out ARCH=arm64 LLVM=1 LLVM_IAS=1 gki_defconfig vendor/renoir.config
make O=out ARCH=arm64 LLVM=1 LLVM_IAS=1 -j$(nproc) Image modules scripts_dtc
```

Out-of-tree modules and devicetrees are built against `out/` using the companion
repositories listed above.

## Updating

`main` follows `android17-6.18` and `android17-6.18-lts` from
`https://android.googlesource.com/kernel/common`. The stable sublevels
(6.18.x) arrive through `-lts`.

Every new sublevel changes the module vermagic, so all of the modules (in-tree
and vendor) have to be rebuilt along with the Image. A new Image with old
modules won't boot.

## License

GPL-2.0, like the Linux kernel. See [COPYING](COPYING).
