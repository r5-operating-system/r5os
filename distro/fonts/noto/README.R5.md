# Noto Sans Arabic and Noto Sans Hebrew in R5

The Noto package R5 installs has Latin, Greek, Cyrillic and Thai, and the
CJK package Japanese, but no Arabic or Hebrew. Without these two, Arabic and
Hebrew text shows as boxes everywhere, in Writan too. The owner chose on
2 Dec 2026 to add them (Writan round 1).

| | |
|---|---|
| Project | Noto fonts, https://github.com/notofonts/arabic and https://github.com/notofonts/hebrew |
| Version | Noto Sans Arabic 2.013, Noto Sans Hebrew 3.001 |
| Archives | `NotoSansArabic-v2.013.zip`, SHA-256 `1301aceaea84c501cf2e6dcfb3182e2328c8eae5725817fcb239672bda7154f1`; `NotoSansHebrew-v3.001.zip`, SHA-256 `df0a71814b4e63644cf40fcc4529111b61266b7a2dafbe95068b29a7520cc3cb` (GitHub releases) |
| License | SIL Open Font License 1.1 (`OFL-NotoSansArabic.txt`, `OFL-NotoSansHebrew.txt`), Copyright 2022 The Noto Project Authors |
| Math | Noto Sans Math 3.000, https://github.com/notofonts/math, `NotoSansMath-v3.000.zip`, SHA-256 `ac351837b41f8a897f020b97fb0f075ad574c1e9669fb5839ada1f92fd748356`, `OFL-NotoSansMath.txt`, Copyright 2022 The Noto Project Authors. Added for Writan's equations (owner, 4 Dec 2026): it has the OpenType `MATH` table the equation layout reads |
| Installed | `/system/data/fonts/ttfonts` through the `haiku` package, next to Manrope (`distro/desktop/build/jam/packages/Haiku`) |

## What is here

From each archive, `full/ttf/*-Regular.ttf` and `*-Bold.ttf` (Math has only Regular), unchanged, and
its `OFL.txt` under a name of its own. `scripts/apply-writan.py` copies them to
`data/system/data/fonts/ttfonts` in the tree.
