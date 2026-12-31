# Boot r5-os.image in VirtualBox on the LAN (bridged Intel PRO/1000).
# Haiku has no VirtualBox Guest Additions in this tree:
# no vboxsf, no auto-resize, no VBox drag-and-drop.
# Text clipboard uses COM1 (named pipe), not Devices > Shared Clipboard.
#
# Usage:
#   powershell -File scripts/run-vbox-r5.ps1
#   powershell -File scripts/run-vbox-r5.ps1 -BridgeAdapter "Wi-Fi"
#   powershell -File scripts/run-vbox-r5.ps1 -ForceConvert
#   powershell -File scripts/run-vbox-r5.ps1 -RawImage /home/you/r5os/x/my.image
#   powershell -File scripts/run-vbox-r5.ps1 -PassBluetooth
#   powershell -File scripts/run-vbox-r5.ps1 -PassDongle
#
# -RawImage boots an own copy (a WSL path) instead of the jammed image, so a
# jam of another session does not matter. -PassBluetooth gives the VM the
# built-in MediaTek MT7922 radio of the 5625U (USB 0x13d3:0x3567) through a
# USB filter; Windows has no Bluetooth while the VM runs. Without it the
# filter is removed, so the radio is never passed by accident.
# -PassDongle does the same for the ASUS USB-BT600 dongle (a Realtek
# RTL8761CU, USB 0x0b05:0x1d70; docs/BLUETOOTH-2.md, step B0). Both can be
# given together. While Windows binds its own BTHUSB driver to the dongle,
# VirtualBox only gets it when it is plugged in after the VM started.
param(
	[string]$VmName = "R5OS",
	[string]$BridgeAdapter = $env:R5_VBOX_BRIDGE,
	[int]$MemoryMb = 2048,
	[int]$Cpus = 2,
	[switch]$NoClip,
	[switch]$ForceConvert,
	[string]$RawImage = "",
	[switch]$PassBluetooth,
	[switch]$PassDongle
)

# The radio that -PassBluetooth hands to the VM, and the filter's name.
$BluetoothVendor = "13d3"
$BluetoothProduct = "3567"
$BluetoothFilter = "R5 Bluetooth MT7922"
$DongleVendor = "0b05"
$DongleProduct = "1d70"
$DongleFilter = "R5 Bluetooth USB-BT600"
$WslHome = (wsl -e sh -c 'echo $HOME')
if (-not $WslHome) { throw "WSL does not answer" }
$SharedImage = "$WslHome/r5os/haiku/generated.x86_64/r5-os.image"
if (-not $RawImage) { $RawImage = $SharedImage }
$OwnImage = $RawImage -ne $SharedImage

# VBoxManage prints progress on stderr; Stop would treat that as fatal.
$ErrorActionPreference = "Continue"

function Find-VBoxManage {
	$cmd = Get-Command VBoxManage -ErrorAction SilentlyContinue
	if ($cmd) {
		return $cmd.Source
	}
	$guess = @(
		"${env:ProgramFiles}\Oracle\VirtualBox\VBoxManage.exe",
		"${env:ProgramFiles(x86)}\Oracle\VirtualBox\VBoxManage.exe"
	)
	foreach ($path in $guess) {
		if (Test-Path $path) {
			return $path
		}
	}
	throw "VBoxManage not found. Install VirtualBox and retry."
}

function Get-RawImagePath {
	$wsl = wsl -e bash -lc "wslpath -w '$RawImage' 2>/dev/null"
	if ($LASTEXITCODE -eq 0 -and $wsl -and (Test-Path $wsl.Trim())) {
		return $wsl.Trim()
	}
	throw "r5-os.image not found. Jam AMD64 first (scripts/jam-r5-raw.sh)."
}

function Assert-WslIdle {
	# jam and QEMU hold this lock; a copy now gives a broken image.
	# flock -n and pgrep both exit 1 for "busy" / "none found"; any other
	# code means WSL could not answer.
	wsl -e flock -n $WslHome/r5os/.jam.lock true
	$busy = ($LASTEXITCODE -eq 1)
	if ($LASTEXITCODE -gt 1 -or $LASTEXITCODE -lt 0) {
		throw "Cannot ask WSL about the jam lock: exit $LASTEXITCODE"
	}
	if (-not $busy) {
		wsl -e bash -lc "pgrep -x jam >/dev/null || pgrep -x qemu-system-x86 >/dev/null"
		if ($LASTEXITCODE -gt 1 -or $LASTEXITCODE -lt 0) {
			throw "Cannot ask WSL about running jobs: exit $LASTEXITCODE"
		}
		$busy = ($LASTEXITCODE -eq 0)
	}
	if ($busy) {
		throw "A jam or QEMU run is busy in WSL; try again when it is done."
	}
}

function Detach-IdeDisk([string]$vbox, [string]$name) {
	& $vbox storageattach $name --storagectl IDE --port 0 --device 0 --medium none 2>&1 | Out-Null
}

function Get-BridgeName([string]$vbox, [string]$preferred) {
	$names = & $vbox list bridgedifs | ForEach-Object {
		if ($_ -match '^Name:\s+(.+)$') { $Matches[1].Trim() }
	}
	if (-not $names) {
		throw "No bridged adapters. Enable a host NIC and retry."
	}
	if ($preferred) {
		$hit = $names | Where-Object { $_ -eq $preferred -or $_ -like "*$preferred*" } | Select-Object -First 1
		if ($hit) { return $hit }
		throw "Bridge adapter '$preferred' not in: $($names -join ', ')"
	}
	return $names[0]
}

$vbox = Find-VBoxManage
$raw = Get-RawImagePath
$outDir = Join-Path $PSScriptRoot "..\generated"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
$vdi = Join-Path (Resolve-Path $outDir) "r5-os.vdi"
$localRaw = Join-Path (Resolve-Path $outDir) "r5-os.img"

Write-Host "R5OS VirtualBox"
Write-Host "  No vboxsf, no auto-resize, no VBox drag-and-drop."
Write-Host "  Text clipboard: COM1 pipe (not Guest Additions)."
Write-Host "  Disk: Intel IDE  NIC: Intel PRO/1000 (ipro1000)  Net: bridged"
Write-Host "  raw: $raw"

# A running guest rewrites the VDI the whole time, and powering it
# off does too. Neither time says which raw image was converted.
# generated/r5-os.built stores that raw mtime. It is gitignored.
$builtStamp = Join-Path (Resolve-Path $outDir) "r5-os.built"
$vdiEpochBefore = $null
if (Test-Path $vdi) {
	$vdiItem = Get-Item $vdi
	$vdiEpochBefore = [DateTimeOffset]::new($vdiItem.LastWriteTimeUtc).ToUnixTimeSeconds()
}

$wasRunning = $false
$running = & $vbox list runningvms
if ($running -match "`"$VmName`"") {
	$wasRunning = $true
	Write-Host "Stopping $VmName ..."
	& $vbox controlvm $VmName poweroff | Out-Null
	Start-Sleep -Seconds 2
}

$all = & $vbox list vms
$exists = $all -match "`"$VmName`""
if ($exists) {
	Detach-IdeDisk $vbox $VmName
}

# \\wsl.localhost LastWriteTime is often stale. Use the Linux mtime.
$rawEpoch = wsl -e bash -lc "stat -c %Y '$RawImage'"
$builtEpoch = $null
if (Test-Path $builtStamp) {
	$builtText = (Get-Content -Raw $builtStamp).Trim()
	if ($builtText -match '^\d+$') {
		$builtEpoch = [int64]$builtText
	}
}
$reuse = $false
if (-not $ForceConvert -and (Test-Path $vdi) -and $rawEpoch -match '^\d+$') {
	$vdiItem = Get-Item $vdi
	if ($vdiItem.Length -gt 0) {
		if ($builtEpoch -ne $null) {
			$reuse = $builtEpoch -ge [int64]$rawEpoch
		} elseif (-not $wasRunning -and $vdiEpochBefore -ne $null) {
			# No stamp yet, and the disk was not being written by a guest.
			$reuse = $vdiEpochBefore -ge [int64]$rawEpoch
		}
	}
}

if ($reuse) {
	Write-Host "  reusing $vdi (raw not newer; -ForceConvert to rebuild)"
} else {
	# An own copy is not rewritten by a jam.
	if (-not $OwnImage) {
		Assert-WslIdle
	}
	if (Test-Path $vdi) {
		& $vbox closemedium disk $vdi --delete 2>$null | Out-Null
		Remove-Item -Force $vdi -ErrorAction SilentlyContinue
	}
	# Convert from a local NTFS copy. Reading the raw image through
	# \\wsl.localhost on first power-on often hangs until the VM is reset.
	Write-Host "  copying raw image to $localRaw"
	$wslImg = (wsl -e wslpath -u "$localRaw").Trim()
	wsl -e bash -lc "cp -f '$RawImage' '$wslImg'"
	if ($LASTEXITCODE -ne 0 -or -not (Test-Path $localRaw)) {
		throw "copy raw image failed"
	}
	& $vbox convertfromraw $localRaw $vdi --format VDI --variant Fixed
	if ($LASTEXITCODE -ne 0) {
		throw "convertfromraw failed"
	}
	Set-Content -Path $builtStamp -Value $rawEpoch.Trim() -NoNewline
	Start-Sleep -Seconds 2
	Write-Host "  new VDI: first boot runs package_daemon for every package."
	Write-Host "  That often takes several minutes. Wait for the desktop."
	Write-Host "  Do not Reset; a guest Restart of this VDI is fast afterwards."
}

if (-not $exists) {
	& $vbox createvm --name $VmName --ostype Other_64 --register | Out-Null
	& $vbox storagectl $VmName --name IDE --add ide --controller PIIX4 | Out-Null
}

$bridge = Get-BridgeName $vbox $BridgeAdapter
Write-Host "  bridge: $bridge"

& $vbox modifyvm $VmName `
	--memory $MemoryMb `
	--cpus $Cpus `
	--firmware bios `
	--rtcuseutc on `
	--mouse usbtablet `
	--audio-driver was `
	--audiocontroller hda `
	--nic1 bridged `
	--bridgeadapter1 $bridge `
	--nictype1 82540EM `
	--cableconnected1 on `
	--graphicscontroller vboxvga `
	--vram 16 `
	--ioapic on `
	--pae off `
	--clipboard-mode disabled `
	--draganddrop disabled `
	--uart1 "0x3F8" 4 `
	--uartmode1 server "\\.\pipe\R5OS-clip"

# Remove the Bluetooth filters first; add them again only when asked.
$info = & $vbox showvminfo $VmName --machinereadable
$indexes = @()
foreach ($line in $info) {
	if ($line -match '^USBFilterName(\d+)="(.*)"$' -and ($Matches[2] -eq $BluetoothFilter -or $Matches[2] -eq $DongleFilter)) {
		$indexes += [int]$Matches[1] - 1
	}
}
foreach ($index in ($indexes | Sort-Object -Descending)) {
	& $vbox usbfilter remove $index --target $VmName | Out-Null
}
if ($PassBluetooth) {
	& $vbox modifyvm $VmName --usbxhci on | Out-Null
	& $vbox usbfilter add 0 --target $VmName --name $BluetoothFilter `
		--vendorid $BluetoothVendor --productid $BluetoothProduct | Out-Null
	if ($LASTEXITCODE -ne 0) {
		throw "usbfilter add failed"
	}
	Write-Host "  Bluetooth: MT7922 ($BluetoothVendor`:$BluetoothProduct) passed to the VM;"
	Write-Host "  Windows has no Bluetooth until the VM is off."
}
if ($PassDongle) {
	& $vbox modifyvm $VmName --usbxhci on | Out-Null
	& $vbox usbfilter add 0 --target $VmName --name $DongleFilter `
		--vendorid $DongleVendor --productid $DongleProduct | Out-Null
	if ($LASTEXITCODE -ne 0) {
		throw "usbfilter add failed"
	}
	Write-Host "  Bluetooth: USB-BT600 ($DongleVendor`:$DongleProduct) passed to the VM."
}

Detach-IdeDisk $vbox $VmName
& $vbox storageattach $VmName --storagectl IDE --port 0 --device 0 --type hdd --medium $vdi
if ($LASTEXITCODE -ne 0) {
	throw "storageattach failed"
}

Write-Host "Starting $VmName ..."
& $vbox startvm $VmName

if (-not $NoClip) {
	Get-CimInstance Win32_Process -Filter "Name = 'powershell.exe'" -ErrorAction SilentlyContinue |
		Where-Object { $_.CommandLine -like "*vbox-clipboard-host.ps1*" } |
		ForEach-Object {
			Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue
		}
	$hostClip = Join-Path $PSScriptRoot "vbox-clipboard-host.ps1"
	Start-Process -FilePath "powershell.exe" -WindowStyle Hidden -ArgumentList @(
		"-NoProfile", "-STA", "-ExecutionPolicy", "Bypass",
		"-File", $hostClip
	) | Out-Null
	Write-Host "  clipboard host: \\.\pipe\R5OS-clip"
}

Write-Host "LAN IPv6/mDNS can work here. QEMU usernet cannot."
