/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "StorageSession.h"

#include <windows.h>
#include <wbemidl.h>

#include <stdio.h>
#include <stdlib.h>


static const wchar_t* kNamespace = L"ROOT\\Microsoft\\Windows\\Storage";
const wchar_t* const StorageSession::kEncryptionNamespace
	= L"ROOT\\CIMV2\\Security\\MicrosoftVolumeEncryption";
// Win32_EncryptableVolume's ProtectionStatus and ConversionStatus
static const uint32_t kProtectionUnknown = 2;
static const uint32_t kEncryptionInProgress = 2;


static std::string
narrow(const wchar_t* text)
{
	if (text == NULL)
		return std::string();
	int length = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL,
		NULL);
	if (length <= 1)
		return std::string();
	std::string result(length - 1, '\0');
	WideCharToMultiByte(CP_UTF8, 0, text, -1, &result[0], length, NULL, NULL);
	return result;
}


static std::wstring
widen(const std::string& text)
{
	int length = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, NULL, 0);
	if (length <= 1)
		return std::wstring();
	std::wstring result(length - 1, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, &result[0], length);
	return result;
}


/*!	WMI hands CIM uint64 values over as decimal text. */
static uint64_t
get_uint64(IWbemClassObject* object, const wchar_t* name)
{
	VARIANT value;
	VariantInit(&value);
	uint64_t result = 0;
	if (SUCCEEDED(object->Get(name, 0, &value, NULL, NULL))) {
		if (value.vt == VT_BSTR)
			result = _wcstoui64(value.bstrVal, NULL, 10);
		else if (value.vt == VT_I4)
			result = (uint32_t)value.lVal;
		else if (value.vt == VT_UI8)
			result = value.ullVal;
		else if (value.vt == VT_I8)
			result = (uint64_t)value.llVal;
	}
	VariantClear(&value);
	return result;
}


/*!	\a missing is the answer when the object does not have the value. */
static uint32_t
get_uint32(IWbemClassObject* object, const wchar_t* name,
	uint32_t missing = 0)
{
	VARIANT value;
	VariantInit(&value);
	uint32_t result = missing;
	if (SUCCEEDED(object->Get(name, 0, &value, NULL, NULL))) {
		if (value.vt == VT_I4)
			result = (uint32_t)value.lVal;
		else if (value.vt == VT_UI4)
			result = value.ulVal;
		else if (value.vt == VT_I2)
			result = (uint16_t)value.iVal;
		else if (value.vt == VT_UI2)
			result = value.uiVal;
		else if (value.vt == VT_UI1)
			result = value.bVal;
		else if (value.vt == VT_BSTR)
			result = (uint32_t)wcstoul(value.bstrVal, NULL, 10);
	}
	VariantClear(&value);
	return result;
}


static std::string
get_string(IWbemClassObject* object, const wchar_t* name)
{
	VARIANT value;
	VariantInit(&value);
	std::string result;
	if (SUCCEEDED(object->Get(name, 0, &value, NULL, NULL))
		&& value.vt == VT_BSTR) {
		result = narrow(value.bstrVal);
	}
	VariantClear(&value);
	return result;
}


static std::string
lower_case(std::string text)
{
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] >= 'A' && text[i] <= 'Z')
			text[i] = text[i] - 'A' + 'a';
	}
	return text;
}


static std::vector<std::string>
get_strings(IWbemClassObject* object, const wchar_t* name)
{
	std::vector<std::string> result;
	VARIANT value;
	VariantInit(&value);
	if (SUCCEEDED(object->Get(name, 0, &value, NULL, NULL))
		&& value.vt == (VT_ARRAY | VT_BSTR) && value.parray != NULL) {
		LONG lower = 0;
		LONG upper = -1;
		SafeArrayGetLBound(value.parray, 1, &lower);
		SafeArrayGetUBound(value.parray, 1, &upper);
		for (LONG i = lower; i <= upper; i++) {
			BSTR text = NULL;
			if (SUCCEEDED(SafeArrayGetElement(value.parray, &i, &text))) {
				result.push_back(narrow(text));
				SysFreeString(text);
			}
		}
	}
	VariantClear(&value);
	return result;
}


static void
read_partition(IWbemClassObject* object, PartitionInfo& partition)
{
	partition.diskNumber = get_uint32(object, L"DiskNumber");
	partition.partitionNumber = get_uint32(object, L"PartitionNumber");
	partition.offset = get_uint64(object, L"Offset");
	partition.size = get_uint64(object, L"Size");
	uint32_t letter = get_uint32(object, L"DriveLetter");
	partition.driveLetter = letter >= 'A' && letter <= 'Z' ? (char)letter : 0;
	partition.gptType = lower_case(get_string(object, L"GptType"));
	partition.path = get_string(object, L"__PATH");
	partition.guid = lower_case(get_string(object, L"Guid"));
	partition.accessPaths = get_strings(object, L"AccessPaths");
}


static void
release_all(std::vector<IWbemClassObject*>& objects)
{
	for (size_t i = 0; i < objects.size(); i++)
		objects[i]->Release();
	objects.clear();
}


static void
put_uint64(IWbemClassObject* object, const wchar_t* name, uint64_t number)
{
	wchar_t text[32];
	swprintf(text, 32, L"%llu", (unsigned long long)number);
	VARIANT value;
	VariantInit(&value);
	value.vt = VT_BSTR;
	value.bstrVal = SysAllocString(text);
	object->Put(name, 0, &value, 0);
	VariantClear(&value);
}


static void
put_string(IWbemClassObject* object, const wchar_t* name,
	const std::string& text)
{
	std::wstring wide = widen(text);
	VARIANT value;
	VariantInit(&value);
	value.vt = VT_BSTR;
	value.bstrVal = SysAllocString(wide.c_str());
	object->Put(name, 0, &value, 0);
	VariantClear(&value);
}


static void
put_bool(IWbemClassObject* object, const wchar_t* name, bool flag)
{
	VARIANT value;
	VariantInit(&value);
	value.vt = VT_BOOL;
	value.boolVal = flag ? VARIANT_TRUE : VARIANT_FALSE;
	object->Put(name, 0, &value, 0);
	VariantClear(&value);
}


// #pragma mark -


StorageSession::StorageSession(const wchar_t* space)
	:
	fInitStatus(-1),
	fComInitialized(false),
	fLocator(NULL),
	fServices(NULL)
{
	HRESULT result = CoInitializeEx(NULL, COINIT_MULTITHREADED);
	if (FAILED(result)) {
		fInitStatus = _SetError("CoInitializeEx", result);
		return;
	}
	fComInitialized = true;

	// RPC_E_TOO_LATE: the program set its own security already.
	result = CoInitializeSecurity(NULL, -1, NULL, NULL,
		RPC_C_AUTHN_LEVEL_DEFAULT, RPC_C_IMP_LEVEL_IMPERSONATE, NULL,
		EOAC_NONE, NULL);
	if (FAILED(result) && result != RPC_E_TOO_LATE) {
		fInitStatus = _SetError("CoInitializeSecurity", result);
		return;
	}

	result = CoCreateInstance(CLSID_WbemLocator, NULL, CLSCTX_INPROC_SERVER,
		IID_IWbemLocator, (void**)&fLocator);
	if (FAILED(result)) {
		fInitStatus = _SetError("CoCreateInstance(WbemLocator)", result);
		return;
	}

	BSTR spaceName = SysAllocString(space != NULL ? space : kNamespace);
	result = fLocator->ConnectServer(spaceName, NULL, NULL, NULL, 0, NULL,
		NULL, &fServices);
	SysFreeString(spaceName);
	if (FAILED(result)) {
		fInitStatus = _SetError("ConnectServer", result);
		return;
	}

	result = CoSetProxyBlanket(fServices, RPC_C_AUTHN_WINNT,
		RPC_C_AUTHZ_NONE, NULL, RPC_C_AUTHN_LEVEL_CALL,
		RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE);
	if (FAILED(result)) {
		fInitStatus = _SetError("CoSetProxyBlanket", result);
		return;
	}

	fInitStatus = 0;
}


StorageSession::~StorageSession()
{
	if (fServices != NULL)
		fServices->Release();
	if (fLocator != NULL)
		fLocator->Release();
	if (fComInitialized)
		CoUninitialize();
}


bool
StorageSession::NamespaceMissing() const
{
	return fInitStatus == (int)WBEM_E_INVALID_NAMESPACE;
}


int
StorageSession::FindPartition(char driveLetter, PartitionInfo& partition)
{
	std::vector<IWbemClassObject*> objects;
	int status = _Query(L"SELECT * FROM MSFT_Partition", objects);
	if (status != 0)
		return status;

	status = -1;
	for (size_t i = 0; i < objects.size(); i++) {
		PartitionInfo info;
		read_partition(objects[i], info);
		if (info.driveLetter == driveLetter) {
			partition = info;
			status = 0;
			break;
		}
	}
	release_all(objects);

	if (status != 0) {
		char message[64];
		snprintf(message, sizeof(message), "no partition has the letter %c",
			driveLetter);
		fLastError = message;
	}
	return status;
}


static void
read_disk_info(IWbemClassObject* object, DiskInfo& disk)
{
	disk.number = get_uint32(object, L"Number");
	disk.size = get_uint64(object, L"Size");
	disk.partitionStyle = (uint16_t)get_uint32(object, L"PartitionStyle");
	disk.busType = (uint16_t)get_uint32(object, L"BusType");
	disk.logicalSectorSize = get_uint32(object, L"LogicalSectorSize");
	disk.healthStatus = (uint16_t)get_uint32(object, L"HealthStatus");
	disk.guid = lower_case(get_string(object, L"Guid"));
	disk.path = get_string(object, L"__PATH");
}


int
StorageSession::GetDisk(uint32_t number, DiskInfo& disk)
{
	wchar_t query[96];
	swprintf(query, 96, L"SELECT * FROM MSFT_Disk WHERE Number = %u",
		number);
	std::vector<IWbemClassObject*> objects;
	int status = _Query(query, objects);
	if (status != 0)
		return status;
	if (objects.size() != 1) {
		release_all(objects);
		fLastError = "the disk was not found";
		return -1;
	}

	read_disk_info(objects[0], disk);
	release_all(objects);
	return 0;
}


int
StorageSession::FindDisk(const std::string& guid, DiskInfo& disk)
{
	std::vector<IWbemClassObject*> objects;
	int status = _Query(L"SELECT * FROM MSFT_Disk", objects);
	if (status != 0)
		return status;
	int found = 0;
	for (size_t i = 0; i < objects.size(); i++) {
		DiskInfo info;
		read_disk_info(objects[i], info);
		if (!guid.empty() && info.guid == guid) {
			disk = info;
			found++;
		}
	}
	release_all(objects);
	if (found != 1) {
		fLastError = found == 0 ? "the disk is not connected"
			: "two disks have the same identity";
		return -1;
	}
	return 0;
}


int
StorageSession::ScanVolume(char driveLetter, uint32_t& _output)
{
	std::vector<IWbemClassObject*> objects;
	int status = _Query(L"SELECT * FROM MSFT_Volume", objects);
	if (status != 0)
		return status;
	std::string path;
	for (size_t i = 0; i < objects.size(); i++) {
		if ((char)get_uint32(objects[i], L"DriveLetter") == driveLetter) {
			path = get_string(objects[i], L"__PATH");
			break;
		}
	}
	release_all(objects);
	if (path.empty()) {
		fLastError = "no volume has that letter";
		return -1;
	}

	IWbemClassObject* in = NULL;
	status = _MethodParams(L"MSFT_Volume", L"Repair", &in);
	if (status != 0)
		return status;
	put_bool(in, L"Scan", true);
	IWbemClassObject* out = NULL;
	status = _ExecMethod(path, L"MSFT_Volume", L"Repair", in, &out);
	in->Release();
	if (status == 0)
		_output = out != NULL ? get_uint32(out, L"Output") : 0;
	if (out != NULL)
		out->Release();
	return status;
}


int
StorageSession::GetEncryptableVolumes(std::vector<EncryptableVolume>& volumes)
{
	std::vector<IWbemClassObject*> objects;
	int status = _Query(L"SELECT * FROM Win32_EncryptableVolume", objects);
	if (status != 0)
		return status;
	volumes.clear();
	for (size_t i = 0; i < objects.size(); i++) {
		EncryptableVolume volume;
		volume.deviceID = get_string(objects[i], L"DeviceID");
		volume.driveLetter = get_string(objects[i], L"DriveLetter");
		volume.protectionStatus = get_uint32(objects[i],
			L"ProtectionStatus", kProtectionUnknown);
		volume.conversionStatus = 0;
		volume.encryptionPercentage = 0;
		IWbemClassObject* out = NULL;
		if (_ExecMethod(get_string(objects[i], L"__PATH"),
				L"Win32_EncryptableVolume", L"GetConversionStatus", NULL,
				&out) == 0 && out != NULL) {
			volume.conversionStatus = get_uint32(out, L"ConversionStatus",
				kEncryptionInProgress);
			volume.encryptionPercentage = get_uint32(out,
				L"EncryptionPercentage");
		} else {
			// Not known: counted as encrypting, so the check stops.
			volume.conversionStatus = kEncryptionInProgress;
		}
		if (out != NULL)
			out->Release();
		volumes.push_back(volume);
	}
	release_all(objects);
	return 0;
}


int
StorageSession::GetPartitions(uint32_t diskNumber,
	std::vector<PartitionInfo>& partitions)
{
	wchar_t query[112];
	swprintf(query, 112,
		L"SELECT * FROM MSFT_Partition WHERE DiskNumber = %u", diskNumber);
	std::vector<IWbemClassObject*> objects;
	int status = _Query(query, objects);
	if (status != 0)
		return status;

	partitions.clear();
	for (size_t i = 0; i < objects.size(); i++) {
		PartitionInfo info;
		read_partition(objects[i], info);
		// sorted by offset
		size_t at = partitions.size();
		while (at > 0 && partitions[at - 1].offset > info.offset)
			at--;
		partitions.insert(partitions.begin() + at, info);
	}
	release_all(objects);
	return 0;
}


int
StorageSession::GetSupportedSize(const PartitionInfo& partition,
	uint64_t& sizeMin, uint64_t& sizeMax)
{
	IWbemClassObject* out = NULL;
	int status = _ExecMethod(partition.path, L"MSFT_Partition",
		L"GetSupportedSize", NULL, &out);
	if (status != 0)
		return status;

	sizeMin = get_uint64(out, L"SizeMin");
	sizeMax = get_uint64(out, L"SizeMax");
	out->Release();
	return 0;
}


int
StorageSession::Resize(const PartitionInfo& partition, uint64_t size)
{
	IWbemClassObject* in = NULL;
	int status = _MethodParams(L"MSFT_Partition", L"Resize", &in);
	if (status != 0)
		return status;
	put_uint64(in, L"Size", size);

	IWbemClassObject* out = NULL;
	status = _ExecMethod(partition.path, L"MSFT_Partition", L"Resize", in,
		&out);
	in->Release();
	if (out != NULL)
		out->Release();
	return status;
}


int
StorageSession::CreatePartition(const DiskInfo& disk, uint64_t offset,
	uint64_t size, const char* gptType)
{
	IWbemClassObject* in = NULL;
	int status = _MethodParams(L"MSFT_Disk", L"CreatePartition", &in);
	if (status != 0)
		return status;
	put_uint64(in, L"Offset", offset);
	put_uint64(in, L"Size", size);
	put_string(in, L"GptType", gptType);
	put_bool(in, L"AssignDriveLetter", false);

	IWbemClassObject* out = NULL;
	status = _ExecMethod(disk.path, L"MSFT_Disk", L"CreatePartition", in,
		&out);
	in->Release();
	if (out != NULL)
		out->Release();
	return status;
}


/*!	MSFT_Partition's method for this is DeleteObject() (what
	Remove-Partition calls).
*/
int
StorageSession::DeletePartition(const PartitionInfo& partition)
{
	IWbemClassObject* out = NULL;
	int status = _ExecMethod(partition.path, L"MSFT_Partition",
		L"DeleteObject", NULL, &out);
	if (out != NULL)
		out->Release();
	return status;
}


int
StorageSession::_Query(const wchar_t* query,
	std::vector<IWbemClassObject*>& objects)
{
	if (fServices == NULL)
		return fInitStatus;

	BSTR language = SysAllocString(L"WQL");
	BSTR text = SysAllocString(query);
	IEnumWbemClassObject* enumerator = NULL;
	HRESULT result = fServices->ExecQuery(language, text,
		WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, NULL,
		&enumerator);
	SysFreeString(language);
	SysFreeString(text);
	if (FAILED(result))
		return _SetError("ExecQuery", result);

	while (true) {
		IWbemClassObject* object = NULL;
		ULONG returned = 0;
		result = enumerator->Next(WBEM_INFINITE, 1, &object, &returned);
		if (FAILED(result) || returned == 0)
			break;
		objects.push_back(object);
	}
	enumerator->Release();
	// ExecQuery() returns before the query ran, so its errors (no access, a
	// provider that failed) come from Next(). A list that stops halfway is
	// not the list.
	if (FAILED(result)) {
		for (size_t i = 0; i < objects.size(); i++)
			objects[i]->Release();
		objects.clear();
		return _SetError("the WMI query", result);
	}
	return 0;
}


int
StorageSession::_MethodParams(const wchar_t* className, const wchar_t* method,
	IWbemClassObject** _params)
{
	BSTR name = SysAllocString(className);
	IWbemClassObject* classObject = NULL;
	HRESULT result = fServices->GetObject(name, 0, NULL, &classObject, NULL);
	SysFreeString(name);
	if (FAILED(result))
		return _SetError("GetObject", result);

	IWbemClassObject* definition = NULL;
	result = classObject->GetMethod(method, 0, &definition, NULL);
	classObject->Release();
	if (FAILED(result) || definition == NULL)
		return _SetError("GetMethod", FAILED(result) ? result : E_FAIL);

	result = definition->SpawnInstance(0, _params);
	definition->Release();
	if (FAILED(result))
		return _SetError("SpawnInstance", result);
	return 0;
}


int
StorageSession::_ExecMethod(const std::string& path, const wchar_t* className,
	const wchar_t* method, IWbemClassObject* inParams,
	IWbemClassObject** _outParams)
{
	(void)className;
	*_outParams = NULL;
	if (fServices == NULL)
		return fInitStatus;

	std::wstring widePath = widen(path);
	BSTR objectPath = SysAllocString(widePath.c_str());
	BSTR methodName = SysAllocString(method);
	IWbemClassObject* out = NULL;
	HRESULT result = fServices->ExecMethod(objectPath, methodName, 0, NULL,
		inParams, &out, NULL);
	SysFreeString(objectPath);
	SysFreeString(methodName);
	if (FAILED(result)) {
		char what[96];
		snprintf(what, sizeof(what), "%s", narrow(method).c_str());
		return _SetError(what, result);
	}

	uint32_t returnValue = out != NULL ? get_uint32(out, L"ReturnValue") : 0;
	if (returnValue != 0) {
		// The Storage API says what went wrong in ExtendedStatus.
		std::string message;
		VARIANT value;
		VariantInit(&value);
		if (out != NULL
			&& SUCCEEDED(out->Get(L"ExtendedStatus", 0, &value, NULL, NULL))
			&& value.vt == VT_UNKNOWN && value.punkVal != NULL) {
			IWbemClassObject* status = NULL;
			if (SUCCEEDED(value.punkVal->QueryInterface(IID_IWbemClassObject,
					(void**)&status))) {
				message = get_string(status, L"Message");
				status->Release();
			}
		}
		VariantClear(&value);
		char text[512];
		snprintf(text, sizeof(text), "%s returned %u%s%s",
			narrow(method).c_str(), returnValue, message.empty() ? "" : ": ",
			message.c_str());
		fLastError = text;
		out->Release();
		return (int)returnValue;
	}

	*_outParams = out;
	return 0;
}


int
StorageSession::_SetError(const char* what, long result)
{
	char text[160];
	snprintf(text, sizeof(text), "%s failed: 0x%08lx", what,
		(unsigned long)result);
	fLastError = text;
	return result != 0 ? (int)result : -1;
}
