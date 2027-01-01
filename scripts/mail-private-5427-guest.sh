#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #5427 (#5204: mail and drafts stay private). Run in WSL,
# after the image build:
#
#   TRTEST_GUEST=scripts/mail-private-5427-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# Runs as the signed-in "user" and prints "trtest: 5427 PASS|FAIL|INFO ...":
#   link       libr5ui.so needs libr5doc.so (readelf or objdump; with
#              neither, INFO with what grep finds in the library);
#   draft-new  Haiku Mail saves a new draft (File > Save as draft, through
#              hey): the draft is 0600 and the drafts folder, made 0755
#              before, is 0700;
#   draft-old  an older 0644 draft, opened and saved again, is 0600;
#   pop3       INFO: POP3 tightens old messages when the mail daemon starts
#              a POP3 account, which needs an account and a server.

PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
h=$(/bin/finddir B_USER_DIRECTORY 2> /dev/null)
[ -n "$h" ] || h=/boot/home/users/user
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
result() { say "5427 $*"; note "5427 $*"; }
hh() { /bin/timeout 5 /bin/hey "$@"; }
mail=application/x-vnd.Be-MAIL
drafts="$h/mail/draft"
mode() { /bin/stat -c %a "$1" 2> /dev/null; }

say start
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 5

# 1. The link.
lib=/boot/system/lib/libr5ui.so
if [ ! -f "$lib" ]; then
	result FAIL link "$lib is missing"
elif [ -x /bin/readelf ] || command -v readelf > /dev/null 2>&1; then
	if /bin/timeout 20 readelf -d "$lib" | grep -q "NEEDED.*\[libr5doc.so\]"; then
		result PASS link "readelf: libr5ui.so needs libr5doc.so"
	else
		result FAIL link "readelf: libr5doc.so is not NEEDED by libr5ui.so"
	fi
elif command -v objdump > /dev/null 2>&1; then
	if /bin/timeout 20 objdump -p "$lib" | grep -q "NEEDED *libr5doc.so"; then
		result PASS link "objdump: libr5ui.so needs libr5doc.so"
	else
		result FAIL link "objdump: libr5doc.so is not NEEDED by libr5ui.so"
	fi
else
	c=$(grep -ac "libr5doc\.so" "$lib" 2> /dev/null)
	result INFO link "no readelf or objdump; grep finds libr5doc.so in" \
		"libr5ui.so ${c:-0} time(s)"
fi

# Mail's compose window is Window 0: Mail has no other window.
quit_mail() {
	hh -s $mail quit > /dev/null 2>&1
	n=0
	while [ $n -lt 10 ] && hh $mail get Name > /dev/null 2>&1; do
		sleep 1; n=$((n + 1))
	done
}

wait_window() {
	n=0
	while [ $n -lt 30 ]; do
		hh $mail get Title of Window 0 > /dev/null 2>&1 && return 0
		sleep 1; n=$((n + 1))
	done
	return 1
}

# save_draft: File > Save as draft in Window 0; Command+S when hey fails.
save_draft() {
	if hh $mail DO MenuItem "Save as draft" of Menu File of MenuBar \
			of Window 0 2>&1 | grep -q "B_OK"; then
		note "saved with hey"
	else
		note "hey failed, Command+S"
		say keys alt s
	fi
	sleep 4
}

# The file in $drafts made after $1 (a marker file), not hidden.
newest_draft() {
	find "$drafts" -maxdepth 1 -type f ! -name ".*" -newer "$1" \
		2> /dev/null | head -1
}

# 2. A new draft, with the drafts folder made 0755 before.
if [ ! -x /boot/system/apps/Mail ]; then
	result INFO draft-new "Haiku Mail is not in this image"
	result INFO draft-old "Haiku Mail is not in this image"
else
	quit_mail
	mkdir -p "$drafts"
	chmod 0755 "$drafts"
	touch /tmp/r5-5427-mark1
	sleep 1
	/boot/system/apps/Mail mailto:r5-5427@example.invalid \
		-subject "r5-5427 new" > /dev/null 2>&1 &
	if ! wait_window; then
		result FAIL draft-new "Mail opened no window"
	else
		sleep 2
		save_draft
		f=$(newest_draft /tmp/r5-5427-mark1)
		if [ -z "$f" ]; then
			result FAIL draft-new "no draft in $drafts"
		else
			fm=$(mode "$f")
			dm=$(mode "$drafts")
			if [ "$fm" = 600 ] && [ "$dm" = 700 ]; then
				result PASS draft-new "draft $fm, folder $dm"
			else
				result FAIL draft-new "draft $fm, folder $dm" \
					"(want 600 and 700)"
			fi
		fi
	fi
	quit_mail

	# 3. An older draft, 0644, opened and saved again.
	if [ -n "$f" ] && [ -f "$f" ]; then
		old="$drafts/r5-5427 old"
		rm -f "$old"
		cp "$f" "$old"
		addattr MAIL:subject "r5-5427 old" "$old"
		chmod 0644 "$old"
		/boot/system/apps/Mail "$old" > /dev/null 2>&1 &
		if ! wait_window; then
			result FAIL draft-old "Mail did not open the old draft"
		else
			sleep 2
			# a draft that has not changed is still saved: Send(false)
			save_draft
			om=$(mode "$old")
			if [ "$om" = 600 ]; then
				result PASS draft-old "older draft saved again: $om"
			else
				result FAIL draft-old "older draft saved again: ${om:-gone}" \
					"(want 600)"
			fi
		fi
		quit_mail
	else
		result INFO draft-old "skipped: no new draft to copy"
	fi
fi

# 4. POP3.
result INFO pop3 "not run: needs a POP3 account and server; the add-on" \
	"tightens old messages when the mail daemon starts the account"

ls -la "$drafts" >> "$out/notes.txt" 2>&1
rm -f /tmp/r5-5427-mark1
say done
