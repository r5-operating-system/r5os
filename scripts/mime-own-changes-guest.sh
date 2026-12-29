#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check that an account keeps only its own changes to a file type
# (docs/design/MIME-OWN-CHANGES.md), over four sign-ins on one disk:
#
#   scripts/build-stability-tests.sh          (mime_own_changes_test)
#   TRTEST_GUEST=scripts/mime-own-changes-guest.sh \
#     TRTEST_EXTRA=<out of the build>/mime_own_changes_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT1
#   ... the same again with OUT1/tracker.image as IMAGE, and OUT2; and so on
#   until OUT4.
#
# The first run tests the rules, then makes the old folder of an account from
# before this change: a copy of every type of the system, with a few changes
# and a base. One type in it is larger than the conversion reads. The sign-in
# of the second run converts the folder. The second run looks at the result,
# sets one type back as Defaults does, and makes the large type small. At the
# sign-in of the third run that one goes over and the other stays as it was
# set. The third run puts a link in place of the old folder, and the fourth
# sees that nothing was taken over or marked. Every result is one line "trtest: mime PASS|FAIL|INFO
# <what>" on the serial port and in trtest-out/notes.txt.
#
# Not here: a real update from an image before this change, "previous state",
# a reset during the conversion and a full disk. They are in the design
# document.

PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
h=$(finddir B_USER_DIRECTORY)
settings=$(finddir B_USER_SETTINGS_DIRECTORY)
out=$h/trtest-out
old=$settings/mime_db
new=$settings/mime_db_changes
base=$settings/system/mime_db_base
sys=/boot/system/data/mime_db
test=$h/mime_own_changes_test
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
result() { say "mime $*"; echo "$*" >> "$out/notes.txt"; }
is() {
	# is WHAT FOUND WANTED
	if [ "$2" = "$3" ]; then
		result "PASS $1"
	else
		result "FAIL $1: '$2', expected '$3'"
	fi
}
# names FILE: its attributes in a fixed order, on one line
names() {
	[ -e "$1" ] || { echo none; return; }
	listattr "$1" 2> /dev/null | grep -o '\(META\|GONE\):[A-Z:_]*' | sort \
		| tr '\n' ' ' | sed 's/ $//'
}
# hash ATTRIBUTE FILE: as in mime_db_base. Not with catattr -r: that one frees
# a buffer that is on its stack.
hash() { "$test" raw "$1" "$2" | sha256sum | cut -c1-16; }
# everything in the old folder, to see that nothing changed it
fingerprint() { "$test" dump "$old" | sha256sum | cut -c1-16; }
# marks: what the conversion wrote on the new folder
marks() {
	listattr "$new" 2> /dev/null | grep -o 'R5:[a-z:/.-]*' | sort | tr '\n' ' ' \
		| sed 's/ $//'
}

say "start $(date +%T)"
sleep 25
# From the second run on the test program was put there by uid 0, and this
# account cannot make it executable: use a copy.
cp "$test" "$out/mime_own_changes_test"
test=$out/mime_own_changes_test
chmod 755 "$test"
result "INFO uid $(id -u)"

if [ ! -e "$out/second" ]; then
	rm -f "$out/notes.txt"
	listattr "$new" 2> /dev/null | grep -q R5:converted \
		&& result "PASS the folder of a new account is marked" \
		|| result "FAIL the folder of a new account is not marked"
	# what the programs of the desktop wrote by themselves
	find "$new" -type f | while read -r f; do
		result "INFO after sign-in: ${f#$new/}: $(names "$f")"
	done
	"$test" > "$out/rules.txt" 2>&1
	grep -v ^PASS "$out/rules.txt" | while read -r l; do result "$l"; done
	result "INFO $(grep -c ^PASS "$out/rules.txt") rules passed"
	is "the rules" "$(tail -1 "$out/rules.txt")" "PASS 0 failed"
	echo test > "$h/no-type"
	result "INFO $("$test" time "$h/no-type")"

	# The old folder.
	rm -rf "$old" "$new" "$base"
	mkdir -p "$old" "$settings/system"
	(cd "$sys" && for s in *; do
		mkdir "$old/$s"
		copyattr "$s" "$old/$s"
		for f in "$s"/*; do
			[ -f "$f" ] && copyattr -d "$f" "$old/$f"
		done
	done)
	# The files of a package are read-only, and copyattr -d copies that too.
	chmod -R u+w "$old"
	is "copied types" "$(find "$old" -type f | wc -l)" \
		"$(find "$sys" -type f | wc -l)"
	# 1. a name and a program of the person's own, without a base
	addattr -c MSDC META:S:DESC "My page" "$old/text/html"
	addattr -c MSIG META:PREF_APP application/x-vnd.Be-STEE "$old/image/png"
	# 2. an icon that equals the base, where the system has a newer one, and a
	#    name that was removed
	copyattr -n META:ICON "$old/text/html" "$old/application/pdf"
	rmattr META:S:DESC "$old/application/pdf"
	{
		echo "R5 mime_db base 1"
		echo application/pdf
		printf '\t%s META:ICON\n' \
			"$(hash META:ICON "$old/application/pdf")"
		printf '\t%s META:S:DESC\n' \
			"$(hash META:S:DESC "$sys/application/pdf")"
	} > "$base"
	# 3. a type of the person's own
	touch "$old/application/x-trtest-own"
	addattr META:TYPE application/x-trtest-own "$old/application/x-trtest-own"
	addattr -c MSDC META:S:DESC "My type" "$old/application/x-trtest-own"
	# 4. a type of a program that is gone: equal to the base
	touch "$old/application/x-trtest-gone"
	addattr META:TYPE application/x-trtest-gone "$old/application/x-trtest-gone"
	{
		echo application/x-trtest-gone
		printf '\t%s META:TYPE\n' \
			"$(hash META:TYPE "$old/application/x-trtest-gone")"
	} >> "$base"
	# 5. a type that is larger than the conversion reads (kMaxTypeSize), in two
	#    values: addattr takes at most 4 MB for one
	addattr -c MSDC META:S:DESC "My gif" "$old/image/gif"
	dd if=/dev/zero of="$out/large" bs=1048576 count=3 2> /dev/null
	addattr -f "$out/large" META:R5TEST "$old/image/gif"
	addattr -f "$out/large" META:R5TEST2 "$old/image/gif"
	is "the large type is large" \
		"$(listattr "$old/image/gif" | grep -c 3145728)" 2
	rm "$out/large"
	is "the changes are in the old folder" \
		"$(catattr -d META:S:DESC "$old/text/html"), $(catattr -d \
			META:PREF_APP "$old/image/png"), $(catattr -d META:S:DESC \
			"$old/image/gif")" \
		"My page, application/x-vnd.Be-STEE, My gif"
	fingerprint > "$out/old"
	touch "$out/second"
	result "INFO first run done; boot this disk again"
elif [ -e "$out/fourth" ]; then
	is "an old folder that is a link: no mark" "$(marks)" ""
	is "an old folder that is a link: nothing taken over" \
		"$(names "$new/image/png")" none
	result "INFO fourth run done"
elif [ -e "$out/third" ]; then
	is "the old folder is as it was" "$(fingerprint)" "$(cat "$out/old")"
	is "nothing is left to do" "$(marks)" "R5:converted"
	is "a type that was set back stays so" "$(names "$new/text/html")" none
	is "the type that was left goes over" "$(names "$new/image/gif")" \
		"META:S:DESC META:TYPE"
	is "own program is still there" "$(catattr -d META:PREF_APP \
		"$new/image/png")" application/x-vnd.Be-STEE
	mv "$old" "$old-real"
	ln -s "$old-real" "$old"
	rm -rf "$new"
	touch "$out/fourth"
	result "INFO third run done; boot this disk again"
else
	is "the old folder is as it was" "$(fingerprint)" "$(cat "$out/old")"
	is "one type is left to do" "$(marks)" "R5:converted R5:todo:image/gif"
	is "nothing of that type is there" "$(names "$new/image/gif")" none
	is "own name" "$(names "$new/text/html")" "META:S:DESC META:TYPE"
	is "own name, value" "$(catattr -d META:S:DESC "$new/text/html")" "My page"
	is "own program" "$(names "$new/image/png")" "META:PREF_APP META:TYPE"
	is "old icon not kept, removed name marked" \
		"$(names "$new/application/pdf")" "GONE:S:DESC META:TYPE"
	is "own type" "$(names "$new/application/x-trtest-own")" \
		"META:S:DESC META:TYPE"
	is "type of a program that is gone" \
		"$(names "$new/application/x-trtest-gone")" none
	# Nothing but these may be there, and nothing that equals the system's.
	find "$new" -type f | while read -r f; do
		type=${f#$new/}
		case $type in
			text/html|image/png|application/pdf|application/x-trtest-own)
				continue;;
		esac
		result "INFO also there: $type: $(names "$f")"
	done
	find "$new" -type f | while read -r f; do
		type=${f#$new/}
		[ -e "$sys/$type" ] || continue
		for a in $(names "$f"); do
			case $a in META:TYPE|GONE:*) continue;; esac
			"$test" raw "$a" "$f" > "$out/a" 2> /dev/null
			"$test" raw "$a" "$sys/$type" > "$out/b" 2> /dev/null || continue
			cmp -s "$out/a" "$out/b" \
				&& result "FAIL $type has the system's $a"
		done
	done
	echo test > "$h/no-type"
	result "INFO $("$test" time "$h/no-type")"
	"$test" delete text/html
	is "set back" "$(names "$new/text/html")" none
	rmattr META:R5TEST "$old/image/gif"
	rmattr META:R5TEST2 "$old/image/gif"
	fingerprint > "$out/old"
	touch "$out/third"
	result "INFO second run done; boot this disk again"
fi

/bin/timeout 60 /bin/sync; sleep 5
say "done $(date +%T)"
