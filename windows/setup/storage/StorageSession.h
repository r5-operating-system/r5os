/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_STORAGE_SESSION_H
#define R5_STORAGE_SESSION_H


#include <stdint.h>

#include <string>
#include <vector>


struct IWbemLocator;
struct IWbemServices;
struct IWbemClassObject;


struct PartitionInfo {
	uint32_t	diskNumber;
	uint32_t	partitionNumber;
	uint64_t	offset;
	uint64_t	size;
	char		driveLetter;		// 0 without one
	std::string	gptType;			// "{...}", lower case
	std::string	path;				// the WMI object path
	std::string	guid;				// "{...}", the partition's own GUID
	std::vector<std::string> accessPaths;	// "\\?\Volume{...}\", "C:\"
};


struct DiskInfo {
	uint32_t	number;
	uint64_t	size;
	uint16_t	partitionStyle;		// 1 MBR, 2 GPT
	uint16_t	busType;			// 7 USB
	uint32_t	logicalSectorSize;
	uint16_t	healthStatus;		// 0 healthy, 1 warning, 2 unhealthy
	std::string	guid;				// "{...}", the GPT's own GUID
	std::string	path;
};


/*!	Win32_EncryptableVolume: BitLocker and device encryption. */
struct EncryptableVolume {
	std::string	deviceID;			// "\\?\Volume{...}\"
	std::string	driveLetter;		// "C:", or empty
	uint32_t	protectionStatus;	// 0 off, 1 on, 2 unknown
	uint32_t	conversionStatus;	// 0 fully decrypted
	uint32_t	encryptionPercentage;
};


/*!	Windows' Storage Management API (WMI, root\Microsoft\Windows\Storage):
	what PowerShell's Get-Partition, Resize-Partition, New-Partition and
	Remove-Partition call, and what Disk Management uses. R5 Setup never
	changes a partition any other way (docs/design/WINDOWS-SETUP.md,
	section 3).

	Methods return 0 on success, otherwise the method's ReturnValue or an
	HRESULT; LastError() says what went wrong in words.
*/
class StorageSession {
public:
	// BitLocker's namespace; Windows without BitLocker does not have it.
	static const wchar_t* const kEncryptionNamespace;

								StorageSession(
									const wchar_t* space = NULL);
								~StorageSession();

			int					InitCheck() const { return fInitStatus; }
			// InitCheck() failed because this Windows does not have the
			// namespace, not because it did not answer.
			bool				NamespaceMissing() const;
			const std::string&	LastError() const { return fLastError; }

			int					FindPartition(char driveLetter,
									PartitionInfo& partition);
			int					GetDisk(uint32_t number, DiskInfo& disk);
			// The disk with that GPT GUID: Windows may give a disk another
			// number at the next start.
			int					FindDisk(const std::string& guid,
									DiskInfo& disk);
			int					GetPartitions(uint32_t diskNumber,
									std::vector<PartitionInfo>& partitions);

			int					GetSupportedSize(
									const PartitionInfo& partition,
									uint64_t& sizeMin, uint64_t& sizeMax);
			int					Resize(const PartitionInfo& partition,
									uint64_t size);
			int					CreatePartition(const DiskInfo& disk,
									uint64_t offset, uint64_t size,
									const char* gptType);
			int					DeletePartition(
									const PartitionInfo& partition);

			// MSFT_Volume.Repair with Scan: Windows' online chkdsk, which
			// only reads. \a _output is its Output, 0 when no errors.
			int					ScanVolume(char driveLetter,
									uint32_t& _output);

			// Only on a session of kEncryptionNamespace.
			int					GetEncryptableVolumes(
									std::vector<EncryptableVolume>& volumes);

private:
			int					_Query(const wchar_t* query,
									std::vector<IWbemClassObject*>& objects);
			int					_ExecMethod(const std::string& path,
									const wchar_t* className,
									const wchar_t* method,
									IWbemClassObject* inParams,
									IWbemClassObject** _outParams);
			int					_MethodParams(const wchar_t* className,
									const wchar_t* method,
									IWbemClassObject** _params);
			int					_SetError(const char* what, long result);

private:
			int					fInitStatus;
			bool				fComInitialized;
			IWbemLocator*		fLocator;
			IWbemServices*		fServices;
			std::string			fLastError;
};


#endif	// R5_STORAGE_SESSION_H
