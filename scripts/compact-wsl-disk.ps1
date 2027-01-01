# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
#
# Give the free space inside WSL back to Windows. Nothing inside WSL is
# deleted; only blocks that are already free are returned.
#
# WSL 3 stores ext4.vhdx as an NTFS sparse file and mounts / with discard, so
# fstrim is enough. It does not stop WSL. diskpart "compact vdisk" refuses a
# sparse file, and is only tried with -Diskpart for an older, non-sparse disk;
# that stops ALL of WSL and asks for elevation (UAC).
#
#   powershell -ExecutionPolicy Bypass -File scripts\compact-wsl-disk.ps1 [-Distro Ubuntu] [-Diskpart]
param([string]$Distro = "Ubuntu", [switch]$Diskpart, [switch]$Elevated, [string]$Vhd)

Add-Type -Namespace R5 -Name Disk -MemberDefinition @'
[DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
public static extern uint GetCompressedFileSizeW(string name, out uint high);
'@

function Get-OnDisk([string]$path) {
	$high = [uint32]0
	$low = [R5.Disk]::GetCompressedFileSizeW($path, [ref]$high)
	return ([uint64]$high -shl 32) + $low
}

if ($Elevated) {
	$log = Join-Path $env:TEMP "compact-wsl-disk.log"
	$script = Join-Path $env:TEMP "compact-wsl-disk.txt"
	"select vdisk file=`"$Vhd`"`r`nattach vdisk readonly`r`ncompact vdisk`r`ndetach vdisk" |
		Set-Content -Encoding ascii $script
	diskpart /s $script *> $log
	$code = $LASTEXITCODE
	Remove-Item $script -ErrorAction SilentlyContinue
	exit $code
}

$key = Get-ChildItem HKCU:\Software\Microsoft\Windows\CurrentVersion\Lxss |
	ForEach-Object { Get-ItemProperty $_.PSPath } |
	Where-Object { $_.DistributionName -eq $Distro } | Select-Object -First 1
if ($null -eq $key) { Write-Error "no WSL distro $Distro"; exit 1 }
$Vhd = Join-Path $key.BasePath "ext4.vhdx"
if (-not (Test-Path $Vhd)) { Write-Error "missing $Vhd"; exit 1 }

$before = Get-OnDisk $Vhd
Write-Output ("{0}: {1:N1} GB on disk before" -f $Vhd, ($before / 1GB))
wsl -d $Distro -u root -e /usr/sbin/fstrim -v /
if ($LASTEXITCODE -ne 0) { Write-Error "fstrim failed"; exit 1 }

$sparse = ((Get-Item $Vhd).Attributes -band [IO.FileAttributes]::SparseFile) -ne 0
if ($Diskpart) {
	if ($sparse) {
		Write-Output "the disk is sparse; diskpart cannot compact it and fstrim already did"
	} else {
		wsl --shutdown
		Start-Sleep -Seconds 8
		$p = Start-Process powershell -Verb RunAs -Wait -PassThru -ArgumentList @(
			"-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "`"$PSCommandPath`"",
			"-Elevated", "-Vhd", "`"$Vhd`"")
		$log = Join-Path $env:TEMP "compact-wsl-disk.log"
		if (Test-Path $log) { Get-Content $log }
		if ($p.ExitCode -ne 0) { Write-Output "diskpart exit $($p.ExitCode)" }
	}
}

$after = Get-OnDisk $Vhd
Write-Output ("{0:N1} GB on disk after, {1:N1} GB returned; C: has {2:N0} GB free" -f
	($after / 1GB), (($before - $after) / 1GB), ((Get-PSDrive C).Free / 1GB))
