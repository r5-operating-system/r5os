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
	std::string	path;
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
								StorageSession();
								~StorageSession();

			int					InitCheck() const { return fInitStatus; }
			const std::string&	LastError() const { return fLastError; }

			int					FindPartition(char driveLetter,
									PartitionInfo& partition);
			int					GetDisk(uint32_t number, DiskInfo& disk);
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
