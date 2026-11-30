# Linux display state on the Ryzen 5 5625U (reference data)

Two register state dumps of the display block under Linux, with a picture on the HDMI monitor (1920x1080 at 60 Hz). They are R5's reference for the HDMI work (`docs/DISPLAY-DCN.md`, round 14; issue #4719).

| File | Taken | Kernel command line |
|---|---|---|
| `linux-state-iommu.txt` | 30 Nov 2026, 15:49 UTC | `initrd=\arch\boot\x86_64\initramfs-linux.img archisobasedir=arch archisosearchuuid=2026-11-01-08-42-25-00` |
| `linux-state-noiommu.txt` | 30 Nov 2026, 16:48 UTC | the same plus `amd_iommu=off` |

- Kernel: Arch Linux live image, `7.2.11-arch1-1`, amdgpu loaded.
- Machine: HP ENVY x360 15 with the Ryzen 5 5625U, PCI `0000:04:00.0`.
- Made with `scripts/hw-trace/capture-state.sh` (planted as `state.sh` on the trace stick, with `state-dump.py` and `dcn21-regs-state.txt` as `regs-state.txt`): `mount /dev/disk/by-label/R5TRACE /mnt && bash /mnt/state.sh`. These are its second pass, `state/linux-state-2.txt`.
- Format: one line per register read, `<name> 0x<byte offset in BAR5> 0x<value>`. Only blocks that were powered and clocked were read (`docs/HARDWARE-BRINGUP.md`, "State dump"). The gate registers appear twice.
- Register values only. dmesg, the DRM state and the other files of a capture stay out of the repository, because they can hold serial numbers (`docs/HARDWARE-BRINGUP.md`, privacy).

Compare with R5: `scripts/hw-trace/state-diff.py scripts/hw-trace/dcn21-regs-state.txt linux-state-noiommu.txt <R5 radeon_hd_dcn_state_after>`. The no-IOMMU file is the reference for dc's DML values (`scripts/dcn21-noiommu-values.py`).
