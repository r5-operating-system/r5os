#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
#
# The WSL Haiku tree is shared by every worktree. apply-overlay.sh copies a
# worktree's distro/ into it, but never removed what another worktree had
# copied there before, so one session's build could fail on files of a
# session that was still in progress.
#
# apply-overlay.sh calls "tree-owner.sh begin" before it copies and
# "tree-owner.sh end" after. end records which paths of the tree the apply
# wrote (by change time, also a copy equal to the Haiku HEAD), with their
# content hash, and
# keeps the old time of a path whose content did not change (see end).
# begin puts those paths back as they are in the Haiku git HEAD of the
# tree (a tracked file) or removes them (a new file), also when the last
# apply came from the same worktree, which may be on another branch now.
# Only paths that an apply wrote are touched; nothing else in the tree is.
#
# Run it only under build-lock.sh. The record lives next to the lock file.
set -euo pipefail

cmd=${1:?usage: tree-owner.sh begin|end|seal <worktree root>}
ROOT=${2:?usage: tree-owner.sh begin|end|seal <worktree root>}
TREE="$(readlink -f "$ROOT/haiku")"
LOCK_FILE="${R5_BUILD_LOCK_FILE:-${TREE%/*}/.r5-build.lock}"
STATE="${R5_TREE_OWNER_DIR:-$(dirname "$LOCK_FILE")/.r5-tree-owner}"
OWNER="$(readlink -f "$ROOT")"
HERE="$(cd "$(dirname "$0")" && pwd)"

if [ "${R5_BUILD_LOCK_HELD:-}" != 1 ]; then
	echo "tree-owner: run under build-lock.sh" >&2
	exit 1
fi
mkdir -p "$STATE"

case "$cmd" in
begin)
	touch "$STATE/marker"
	prev="$(cat "$STATE/owner" 2>/dev/null || true)"
	cd "$TREE"
	# 7 Dec 2026: end keeps the old time of a path whose content is the
	# one it recorded (see end). That is only right when nothing changed
	# the tree between that end and this begin. A session that copied its
	# own files into the tree and ran jam by hand (not build-locked.sh)
	# left objects built from its files while the record still named the
	# content before; the next apply wrote that content back, got the old
	# time, and jam linked the other session's objects (an undefined
	# OpenArchiveAsFolder in libtracker twice; it can also go through
	# without an error). So begin first compares the tree with the record:
	# every recorded path must still have its recorded content, and no
	# other path may be changed. If anything differs, those paths are put
	# back as well and the record is dropped, so every path this apply
	# writes gets the time of now and the build is a full one.
	rm -f "$STATE/foreign"
	if [ -f "$STATE/hashes" ]; then
		python3 "$HERE/tree_owner_status.py" check "$STATE" "$TREE" || true
	fi
	if [ -s "$STATE/foreign" ]; then
		echo "tree-owner: the tree changed outside an apply since the last" \
			"build ($(wc -l < "$STATE/foreign") paths, first ones below);" \
			"putting them back and dropping the record (full build)" >&2
		head -n 10 "$STATE/foreign" | sed 's/^/tree-owner:   /' >&2
		rm -f "$STATE/hashes"
		touch "$STATE/files"
		cat "$STATE/foreign" >> "$STATE/files"
		LC_ALL=C sort -u -o "$STATE/files" "$STATE/files"
		rm -f "$STATE/foreign"
	elif [ -z "$prev" ]; then
		echo "tree-owner: no record of an earlier apply; nothing to put back" >&2
		exit 0
	fi
	# 12 Dec 2026 (#4968): also when the last apply came from this same
	# worktree. A worktree changes branch between builds; a file that only
	# the earlier branch's distro/ had stayed in the tree (PadBlocker.cpp
	# of #5311, and padblocker failed to link on a branch without it).
	# Putting back costs no rebuild: end gives a path whose content is the
	# recorded one its recorded time again.
	echo "tree-owner: putting back $(wc -l < "$STATE/files") paths of" \
		"${prev:-an unknown owner}" >&2
	# Tracked paths: back to HEAD. The rest: remove.
	git ls-files | LC_ALL=C sort > "$STATE/all"
	LC_ALL=C sort "$STATE/files" | LC_ALL=C comm -12 - "$STATE/all" > "$STATE/tracked"
	if [ -s "$STATE/tracked" ]; then
		git --literal-pathspecs restore --source=HEAD --worktree \
			--pathspec-from-file="$STATE/tracked"
	fi
	LC_ALL=C sort "$STATE/files" | LC_ALL=C comm -23 - "$STATE/all" | while IFS= read -r p; do
		rm -f -- "$p"
		rmdir -p --ignore-fail-on-non-empty -- "$(dirname -- "$p")" 2>/dev/null || true
	done
	rm -f "$STATE/all" "$STATE/tracked"
	# The owner changes in end, so a failed apply puts these back again.
	;;
end)
	cd "$TREE"
	# Changed or new paths whose change time is after begin: this apply's.
	git status --porcelain=v1 -z -uall | while IFS= read -r -d '' e; do
		printf '%s\0' "${e:3}"
	done | xargs -0 -r sh -c 'find "$@" -prune -cnewer "$0" -print 2>/dev/null' \
		"$STATE/marker" > "$STATE/new" || true
	# 11 Dec 2026 (#4968): also every other file this apply wrote. git
	# status does not list a copy whose content is the Haiku HEAD's (31 of
	# the 37 intel_extreme files, most of usb_webcam) or an ignored file,
	# so those kept the time of now and were compiled again on every
	# build (62 objects, intel_extreme.h also in agp_gart). The build
	# output (generated*) and .git are not part of the tree.
	find . \( -path ./.git -o -path './generated*' \) -prune -o \
		-type f -cnewer "$STATE/marker" -print 2>/dev/null \
		| sed 's#^\./##' >> "$STATE/new" || true
	LC_ALL=C sort -u -o "$STATE/new" "$STATE/new"
	# begin put every recorded path back, so the record is what this apply
	# wrote (12 Dec 2026; before, a later apply of the same worktree kept
	# the paths of its earlier ones).
	# 16 Nov 2026: the applies copy with shutil.copy2, which keeps the
	# source's modification time. When another worktree built here in
	# between, its objects are newer than this worktree's older files, and
	# jam kept them (libr5icons.so without r5_level_glyph_draw, so libr5wifi
	# and libr5bt failed to link). Since then every path an apply writes
	# after a change of owner got the time of now, so almost every build
	# was a full one (13,881 targets, 10 minutes instead of 3), because
	# several sessions build in turn.
	#
	# 7 Dec 2026: compare content instead. end records, for every path in
	# the record, its SHA-1 and its modification time (the file "hashes").
	# jam runs right after end, so the objects in the tree are built from
	# exactly that content, at that time or later. At the next end, each
	# path this apply wrote:
	#   - with the same content as recorded gets the recorded time back:
	#     the tree is then exactly as the last build saw it, so jam does
	#     not build it again (begin and the apply rewrote it, with a new
	#     or an old time, but the bytes are the same);
	#   - with other content, or with no record, gets the time of now, so
	#     it is newer than every object built from the old content. That
	#     is the 16 Nov guarantee, now also for the same owner.
	# A path that begin put back to HEAD and this apply did not write again
	# got the time of now from git restore, so it is built again too.
	# jam-r5-raw.sh writes r5_os_version.h, r5_whatsnew.txt and
	# AboutSystem.rdef after end, always with the time of now, so the
	# record of those three may be older than what jam saw without harm.
	# Hashing the ~2,400 recorded paths takes about a second; this was
	# chosen over comparing in every apply-*.py, which would mean changing
	# some 60 scripts and every copy in them.
	python3 - "$STATE" "$TREE" <<'PY'
import hashlib, os, sys, time

state, tree = sys.argv[1], sys.argv[2]
os.chdir(tree)

def sha1(path):
	h = hashlib.sha1()
	with open(path, "rb") as f:
		for block in iter(lambda: f.read(1 << 20), b""):
			h.update(block)
	return h.hexdigest()

recorded = {}
try:
	with open(os.path.join(state, "hashes"), encoding="utf-8") as f:
		for line in f:
			digest, mtime, path = line.rstrip("\n").split("\t", 2)
			recorded[path] = (digest, int(mtime))
except FileNotFoundError:
	pass

now = time.time_ns()
kept = touched = 0
changed = []
with open(os.path.join(state, "new"), encoding="utf-8") as f:
	written = [line.rstrip("\n") for line in f if line.strip()]
for path in written:
	# A symlink is left alone: os.utime follows it and gave its target,
	# often a file this apply did not change, the time of now (#4968).
	# jam sees the target's time, and the target is in the list itself
	# when the apply wrote it.
	if os.path.islink(path):
		continue
	if not os.path.isfile(path):
		if os.path.exists(path):
			os.utime(path)
			touched += 1
			changed.append(path)
		continue
	st = os.stat(path)
	old = recorded.get(path)
	if old is not None and old[0] == sha1(path):
		if st.st_mtime_ns != old[1]:
			os.utime(path, ns=(st.st_atime_ns, old[1]))
		kept += 1
	else:
		os.utime(path, ns=(st.st_atime_ns, now))
		touched += 1
		changed.append(path)
print(f"tree-owner: {touched} paths changed (time now), "
	f"{kept} unchanged (time of the last build)", file=sys.stderr)
# The first ones by name, so a build without changes shows what still
# differs from the last build (#4968).
for path in changed[:20]:
	print(f"tree-owner:   changed {path}", file=sys.stderr)
PY
	LC_ALL=C sort -u "$STATE/new" > "$STATE/files"
	rm -f "$STATE/new"
	# The content and time jam will see (sealed again by jam-r5-raw.sh right
	# before jam, after the files it writes): the next end compares with it,
	# and the next begin checks the whole tree against it.
	python3 "$HERE/tree_owner_status.py" seal "$STATE" "$TREE"
	printf '%s\n' "$OWNER" > "$STATE/owner"
	echo "tree-owner: $(wc -l < "$STATE/files") paths recorded for $OWNER" >&2
	;;
seal)
	# jam-r5-raw.sh, right before jam: record the tree as jam sees it.
	python3 "$HERE/tree_owner_status.py" seal "$STATE" "$TREE"
	;;
*)
	echo "usage: tree-owner.sh begin|end|seal <worktree root>" >&2
	exit 1
	;;
esac
