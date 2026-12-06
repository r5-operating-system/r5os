# Spelling Kit data

The dictionaries and hyphenation patterns that `libr5spell.so` reads. They
are data, unmodified upstream files, each under its own licence (the
`licenses` folders here, shipped in the image next to the files). The kit's
code is R5's own (MIT) and reads the documented formats; no Hunspell or
Hyphen code is used.

`scripts/apply-writan.py` copies `spelling/` and `hyphenation/` to
`data/r5` in the Haiku tree; the haiku package installs them in
`/boot/system/data/spelling` and `/boot/system/data/hyphenation`.

## Spelling (Hunspell format, `.aff` and `.dic`)

| Files | Upstream | Licence |
|---|---|---|
| `en_US.*` | SCOWL 2026.02.25 (`en_US` Hunspell dictionary from wordlist.aspell.net) | SCOWL licence (MIT-like), affix file BSD (Ispell, Geoff Kuenning); `licenses/README_en_US.txt` |
| `en_GB.*` | SCOWL 2026.02.25 (`en_GB-ise`) | as above; `licenses/README_en_GB.txt` |
| `nl_NL.*` | OpenTaal 2.20.19 (github.com/OpenTaal/opentaal-hunspell) | BSD-3-Clause or CC-BY-3.0; R5 uses BSD-3-Clause; `licenses/LICENSE_nl_NL.txt` |
| `fr_FR.*` | Grammalecte 7.7, "toutes variantes", from Debian's `hunspell-fr_7.7.orig.tar.xz` (sha256 `8f595a322bd942816d5d4087d420a8bb414e5369c9f89df6ffa3cf60d5ae56e6`) | MPL-2.0; `licenses/README_fr_FR.txt`; the MPL text is in the image as `/boot/system/data/licenses/MPL v2.0` and here in `LICENSES/MPL-2.0.txt` |

## Hyphenation (TeX patterns from hyph-utf8, CTAN)

| Files | Licence |
|---|---|
| `hyph-en-us.*` | permissive, Gerard D.C. Kuiken; `licenses/hyph-en-us.lic.txt` |
| `hyph-en-gb.*` | MIT, Dominik Wujastyk, Graham Toal; `licenses/hyph-en-gb.lic.txt` |
| `hyph-nl.*` | MIT, Piet Tutelaers; `licenses/hyph-nl.lic.txt` |
| `hyph-fr.*` | MIT, Daniel Flipo, Bernard Gaulle, Arthur Reutenauer; `licenses/hyph-fr.lic.txt` |
| `hyph-de-1996.*` | MIT, Stephan Hennig, Werner Lemberg, Günter Milde, Sander van Geloven, Georg Pfeiffer, Gisbert W. Selke, Tobias Wendorf, Keno Wehr (version 2024-02-28, German reformed spelling); `licenses/hyph-de-1996.lic.txt`. Used for every German language code |

`.pat.txt` holds one pattern per line, `.hyp.txt` the exceptions. The
`.lic.txt` files are the licence headers of the `.tex` files; the kit also
reads the hyphen minimums (`hyphenmins`) from them.

German has hyphenation patterns since round 7 of Writan (owner, 4 Dec 2026). A German dictionary waits for a source that is not GPL: igerman98 is GPL-2.0 or GPL-3.0 only since 20161207, when it dropped the OASIS licence.
