#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Run jam on the targets of the compile check (docs/design/CI-COMPILE.md):
#
#   compile.sh <repo root> <plan.json> <log file> <target>...
#
# All cores, -q (stop at the first failed target, like jam-r5-raw.sh). The
# output goes to the log and, through annotate.py, to the job log with the
# errors marked on the pull request. The @r5-raw profile with the action
# "build" builds only the named targets, under the profile, as the WSL
# build does (Haiku's MiscRules, ProcessBuildProfile).
#
# A name compile-plan.py read from a Jamfile that jam does not know (a
# rule the plan cannot see through) is dropped and the broad set is built
# in its place, once.
set -uo pipefail
ROOT="$(cd "${1:?repo root}" && pwd)"
PLAN="${2:?plan.json}"
LOG="${3:?log file}"
shift 3
targets=("$@")
HERE="$(cd "$(dirname "$0")" && pwd)"
GEN="$ROOT/haiku/generated.x86_64"
rev="$(bash "$ROOT/scripts/r5-version.sh" --revision)"
jobs="$(nproc)"
: > "$LOG"

run_jam() {
	echo "jam -q -j$jobs @r5-raw build $*"
	(cd "$GEN" && jam -q -j"$jobs" -sHAIKU_REVISION="$rev" @r5-raw build "$@") 2>&1 \
		| tee -a "$LOG" | python3 "$HERE/annotate.py" "$ROOT" "$PLAN"
}

run_jam "${targets[@]}"
status=$?
if [[ $status -ne 0 ]]; then
	unknown=()
	for t in "${targets[@]}"; do
		if grep -qxF "don't know how to make $t" "$LOG"; then
			unknown+=("$t")
		fi
	done
	if [[ ${#unknown[@]} -gt 0 ]]; then
		echo "::warning title=compile check::jam has no target ${unknown[*]};" \
			"building the broad set instead"
		mapfile -t broad < <(python3 -c 'import importlib.util,sys
spec = importlib.util.spec_from_file_location("p", sys.argv[1])
m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m)
print("\n".join(m.BROAD))' "$HERE/compile-plan.py")
		keep=()
		for t in "${targets[@]}"; do
			[[ " ${unknown[*]} " == *" $t "* ]] || keep+=("$t")
		done
		run_jam "${broad[@]}" "${keep[@]}"
		status=$?
	fi
fi
echo "jam_exit=$status"
exit $status
