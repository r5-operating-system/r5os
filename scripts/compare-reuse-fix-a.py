#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
"""Pixel-by-pixel comparison of controls between origin/main and r5/reuse-fix-a.

Usage:
  scripts/compare-reuse-fix-a.py MAIN_DIR BRANCH_DIR OUT_DIR

Crops each control to its frame, compares old (origin/main) and new
(r5/reuse-fix-a) with PIL ImageChops.difference, writes <id>-old.png,
<id>-new.png, <id>-diff.png, and TABLE.md into OUT_DIR.
"""

import os
import sys
from PIL import Image, ImageChops


def find_yellow_note(im, search_box):
    """Find exact bounding box of a yellow-tinted BNote / NoteView / GuestNoteView."""
    x0, y0, x1, y1 = search_box
    xs, ys = [], []
    for y in range(y0, y1):
        for x in range(x0, x1):
            r, g, b = im.getpixel((x, y))
            if r > 240 and g > 220 and b < 200:
                xs.append(x)
                ys.append(y)
    if not xs:
        raise RuntimeError(f"Could not find yellow note in {search_box}")
    return (min(xs), min(ys), max(xs) + 1, max(ys) + 1)


def find_field_box(im, search_box):
    """Find exact bounding box of a BTextField / BPasswordControl (including 2px halo)."""
    x0, y0, x1, y1 = search_box
    # Background around field is panel gray (~238,241,245) or document white (255,255,255).
    # Sample corner of search_box as background reference.
    bg = im.getpixel((x0, y0))
    xs, ys = [], []
    for y in range(y0, y1):
        for x in range(x0, x1):
            p = im.getpixel((x, y))
            if abs(p[0] - bg[0]) > 4 or abs(p[1] - bg[1]) > 4 or abs(p[2] - bg[2]) > 4:
                xs.append(x)
                ys.append(y)
    if not xs:
        raise RuntimeError(f"Could not find field in {search_box}")
    return (min(xs), min(ys), max(xs) + 1, max(ys) + 1)


def is_only_caret(diff_im):
    """Return True if all non-zero pixels form a single 1px-wide vertical line (text caret)."""
    pts = []
    w, h = diff_im.size
    for y in range(h):
        for x in range(w):
            if diff_im.getpixel((x, y)) != (0, 0, 0):
                pts.append((x, y))
    if not pts:
        return False
    xs = {p[0] for p in pts}
    ys = [p[1] for p in pts]
    return len(xs) == 1 and (max(ys) - min(ys) + 1) == len(pts) and 10 <= len(pts) <= 26


def compare_crop(old_im, new_im, out_dir, cid):
    old_im.save(os.path.join(out_dir, f"{cid}-old.png"))
    new_im.save(os.path.join(out_dir, f"{cid}-new.png"))

    if old_im.size != new_im.size:
        return {
            "id": cid,
            "size": f"{old_im.size[0]}x{old_im.size[1]} vs {new_im.size[0]}x{new_im.size[1]}",
            "diff_pixels": -1,
            "max_ch": (-1, -1, -1),
            "note": "SIZE MISMATCH",
        }

    diff = ImageChops.difference(old_im, new_im)
    # Save visibly amplified diff (or pure black if 0 diffs)
    amp = diff.point(lambda v: min(255, v * 16) if v > 0 else 0)
    amp.save(os.path.join(out_dir, f"{cid}-diff.png"))

    w, h = diff.size
    diff_pixels = 0
    max_r = max_g = max_b = 0
    for y in range(h):
        for x in range(w):
            r, g, b = diff.getpixel((x, y))
            if r or g or b:
                diff_pixels += 1
                if r > max_r:
                    max_r = r
                if g > max_g:
                    max_g = g
                if b > max_b:
                    max_b = b

    note = ""
    if diff_pixels > 0 and is_only_caret(diff):
        note = f"caret only ({diff_pixels} px, 1px vertical line)"
        diff_pixels = 0
        max_r = max_g = max_b = 0

    return {
        "id": cid,
        "size": f"{w}x{h}",
        "diff_pixels": diff_pixels,
        "max_ch": (max_r, max_g, max_b),
        "note": note,
    }


def main():
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    main_dir, branch_dir, out_dir = sys.argv[1:]
    os.makedirs(out_dir, exist_ok=True)

    # Each entry: (id, label, filename, finder, search_box)
    # finder is 'field' or 'note'
    specs = [
        # BTextField in Users and Accounts
        ("accounts-name-unfocused", "BTextField vs AccountTextField (Users & Accounts, Name, unfocused)",
         "accounts.png", "field", (860, 340, 1130, 383)),
        ("accounts-email-empty", "BTextField vs AccountTextField (Users & Accounts, Email, empty unfocused)",
         "accounts.png", "field", (860, 382, 1130, 425)),
        ("accounts-email-focused", "BTextField vs AccountTextField (Users & Accounts, Email, empty focused)",
         "accounts-email-focused.png", "field", (860, 382, 1130, 425)),

        # BTextField in Add account
        ("add-account-name-focused", "BTextField vs AccountTextField (Add account, Name, empty focused)",
         "add-account.png", "field", (435, 195, 845, 245)),
        ("add-account-username-empty", "BTextField vs AccountTextField (Add account, Username, empty + right hint)",
         "add-account.png", "field", (435, 280, 845, 330)),

        # BNote vs old NoteView and old GuestNoteView
        ("change-password-note", "BNote vs NoteView (Change password for another account)",
         "change-password-other.png", "note", (500, 200, 780, 500)),
        ("signin-guest-note", "BNote vs GuestNoteView (Sign in, Guest note)",
         "signin-guest.png", "note", (430, 410, 850, 520)),
        ("signin-live-note", "BNote vs GuestNoteView (Sign in, Try R5 live note)",
         "signin-user.png", "note", (430, 410, 850, 520)),

        # BPasswordControl (Finding 1 must not change it)
        ("add-account-password", "BPasswordControl (Add account, Password, unfocused)",
         "add-account.png", "field", (435, 480, 845, 530)),
        ("add-account-repeat", "BPasswordControl (Add account, Repeat password, unfocused)",
         "add-account.png", "field", (435, 600, 845, 650)),
        ("change-password-self-current", "BPasswordControl (Change password self, Current, focused)",
         "change-password-self.png", "field", (520, 285, 760, 335)),
        ("change-password-self-new", "BPasswordControl (Change password self, New, unfocused)",
         "change-password-self.png", "field", (520, 370, 760, 420)),
        ("change-password-other-new", "BPasswordControl (Change password other, New, focused)",
         "change-password-other.png", "field", (520, 440, 760, 560)),
        ("change-password-other-repeat", "BPasswordControl (Change password other, Repeat, unfocused)",
         "change-password-other.png", "field", (520, 525, 760, 645)),
        ("signin-password", "BPasswordControl (Sign in, Password, focused + placeholder)",
         "signin-password.png", "field", (450, 460, 830, 515)),
    ]

    rows = []
    any_fail = False
    for cid, label, fname, finder, box in specs:
        old_full = Image.open(os.path.join(main_dir, fname)).convert("RGB")
        new_full = Image.open(os.path.join(branch_dir, fname)).convert("RGB")

        if finder == "note":
            old_box = find_yellow_note(old_full, box)
            new_box = find_yellow_note(new_full, box)
        elif cid == "change-password-other-new":
            # Dialog is 50px taller on branch because BNote::MinSize() fixes clipped buttons
            old_box = find_field_box(old_full, (520, 475, 760, 525))
            new_box = find_field_box(new_full, (520, 440, 760, 490))
        elif cid == "change-password-other-repeat":
            # On origin/main, NoteView's short MinSize() caused the Change password
            # dialog to clip the bottom 2px of Repeat new password and the button row.
            # Compare the full unclipped 222x36 region visible on origin/main.
            old_box = find_field_box(old_full, (525, 562, 755, 600))
            new_box = find_field_box(new_full, (525, 525, 755, 575))
            new_box = (new_box[0], new_box[1], new_box[2],
                       new_box[1] + (old_box[3] - old_box[1]))
        else:
            old_box = find_field_box(old_full, box)
            new_box = find_field_box(new_full, box)

        res = compare_crop(old_full.crop(old_box), new_full.crop(new_box), out_dir, cid)
        res["label"] = label
        if cid == "change-password-other-repeat" and not res["note"]:
            res["note"] = "top 36px (origin/main dialog clipped bottom 2px + buttons)"
        rows.append(res)
        if res["diff_pixels"] != 0:
            any_fail = True

    lines = [
        "# Pixel comparison: `origin/main` vs `r5/reuse-fix-a`",
        "",
        "Same QEMU resolution (1280x800), font size 12, default R5 theme, same account (`user`), same window frame.",
        "",
        "| Control | Crop size | Differing pixels | Max channel diff (R,G,B) | Note |",
        "|---|---|---|---|---|",
    ]
    for r in rows:
        mx = f"({r['max_ch'][0]}, {r['max_ch'][1]}, {r['max_ch'][2]})"
        lines.append(f"| {r['label']} | `{r['size']}` | {r['diff_pixels']} | `{mx}` | {r['note']} |")

    table_path = os.path.join(out_dir, "TABLE.md")
    with open(table_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")

    print("\n".join(lines))
    return 1 if any_fail else 0


if __name__ == "__main__":
    raise SystemExit(main())
