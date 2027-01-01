#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Two host tests of the XHCI driver. scripts/usb-host/xhci/xhci_test.cpp is about
# large transfers (issue #6220), and dead_test.cpp about a controller that does
# not answer (issue #6123). They take the functions that they need from xhci.cpp,
# and one header from the Haiku tree, and change nothing there. Under a minute.
#
#   scripts/test-xhci-fragments.sh          this tree: must pass
#   scripts/test-xhci-fragments.sh <dir>    the xhci.cpp and xhci.h in <dir>
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
haiku=${HAIKU:-$HOME/r5os/haiku}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
usb=$root/distro/kernel/src/add-ons/kernel/busses/usb
sources=${1:-$usb}
for file in "$usb/xhci_hardware.h" "$haiku/headers/private/util/DoublyLinkedList.h" \
	"$root/scripts/usb-host/usb_private.h" "$root/scripts/usb-host/xhci/"*; do
	tr -d '\r' < "$file" > "$out/$(basename "$file")"
done
for header in SupportDefs.h KernelExport.h debug.h module.h bus/PCI.h USB3.h \
	lock.h util/AutoLock.h; do
	mkdir -p "$out/$(dirname "$header")"
	: > "$out/$header"
done

for name in "struct xhci_td" "struct xhci_endpoint" "struct xhci_tries"; do
	tr -d '\r' < "$sources/xhci.h" \
		| awk -v name="$name" 'index($0, name) == 1 && /{$/ { on = 1 }
			on { print } on && /^};/ { exit }'
done > "$out/structs.inc"
functions()
{
	for name in "$@"; do
		tr -d '\r' < "$sources/xhci.cpp" \
			| awk -v name="$name(" 'index($0, name) == 1 { print last; on = 1 }
				on { print } on && /^}/ { found = 1; exit } { last = $0 }
				END { exit !found }' || { echo "no $name" >&2; exit 1; }
	done > "$out/functions.inc"
}

functions xhci_error_string xhci_error_status XHCI::_TakeTransfers \
	XHCI::_EndTransfers XHCI::_FreeDescriptors XHCI::_WaitForFinished \
	XHCI::CancelQueuedTransfers \
	XHCI::_LinkDescriptorLocked XHCI::_LinkDescriptorForPipe \
	XHCI::_UnlinkDescriptorForPipe XHCI::HandleTransferComplete \
	XHCI::FinishTransfers
g++ -std=c++17 -g -w -fpermissive -I"$out" -o "$out/test" "$out/xhci_test.cpp"
result=0
timeout 60 "$out/test" || result=1

echo "-- a controller that does not answer"
tr -d '\r' < "$sources/xhci.cpp" \
	| grep -E '^static const (bigtime_t|int32) k(Command|Controller|Abort|Endpoint)' > "$out/constants.inc"
functions xhci_error_string XHCI::_TakeTransfers XHCI::_EndTransfers \
	XHCI::_FreeDescriptors XHCI::_WaitForFinished XHCI::CancelQueuedTransfers \
	XHCI::_LinkDescriptorLocked XHCI::_LinkDescriptorForPipe \
	XHCI::_UnlinkDescriptorForPipe XHCI::_WriteRingEntries \
	XHCI::_RebuildRingLocked XHCI::_IsRingUnknown XHCI::_RingIfAllowed \
	XHCI::_ReleaseDoorbell XHCI::_StopForRestart XHCI::_RestartRing \
	XHCI::_RepairEndpoint XHCI::_GetEndpointState XHCI::GetPortStatus \
	XHCI::SetPortFeature XHCI::ClearPortFeature XHCI::Ring XHCI::QueueCommand \
	XHCI::HandleCmdComplete XHCI::DoCommand XHCI::_WaitForCommand \
	XHCI::_FindCommandEvent XHCI::_AbortCommand XHCI::_DoEndpointCommand \
	XHCI::_StopForGood XHCI::Noop XHCI::SetAddress XHCI::ResetEndpoint \
	XHCI::StopEndpoint XHCI::SetTRDequeue XHCI::ProcessEvents XHCI::WaitOpBits \
	XHCI::_SkipOldEvents XHCI::_KeepDescriptors XHCI::CleanupDevice \
	XHCI::DisableSlot XHCI::_HasCallersMemory XHCI::_StopIfInUse XHCI::_Tries \
	XHCI::_IsLastTry XHCI::_PauseTries \
	XHCI::_RecoverHaltedEndpoint XHCI::RecoverHaltedEndpoint
g++ -std=c++17 -g -w -fpermissive -fsanitize=address,undefined -I"$out" \
	-o "$out/test" "$out/dead_test.cpp"
timeout 60 "$out/test" || result=1
exit $result
