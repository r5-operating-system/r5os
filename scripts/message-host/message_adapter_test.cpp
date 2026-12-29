/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-FileCopyrightText: 2026 Ian Dumych
 * SPDX-License-Identifier: MIT
 */


/*!	swap_data() leaves the bytes behind the last whole value alone (#6323), and
	a damaged message in the old BeOS format leaves the BMessage empty (#6324).
	The cases are the ones of RenkuOS' ByteOrderTest and MessageUnflattenTest,
	and a message in the other byte order. Run by
	scripts/test-message-adapter.sh.
*/


#include <ByteOrder.h>
#include <DataIO.h>
#include <Message.h>
#include <TypeConstants.h>

#include <stdio.h>
#include <string.h>

#include <string>


static int sFailed = 0;


static void
check(bool condition, const char* what)
{
	if (condition)
		return;
	printf("FAILED: %s\n", what);
	sFailed++;
}


static void
test_swap()
{
	const type_code types[] = { B_UINT16_TYPE, B_UINT32_TYPE, B_UINT64_TYPE };
	const size_t sizes[] = { 2, 4, 8 };
	for (int i = 0; i < 3; i++) {
		for (size_t length = 1; length < sizes[i] * 2; length++) {
			uint8 buffer[32];
			for (size_t j = 0; j < sizeof(buffer); j++)
				buffer[j] = j;
			swap_data(types[i], buffer, length, B_SWAP_ALWAYS);
			const size_t whole = length / sizes[i] * sizes[i];
			bool good = true;
			for (size_t j = 0; j < sizeof(buffer); j++) {
				const uint8 expected = j < whole
					? j / sizes[i] * sizes[i] + sizes[i] - 1 - j % sizes[i] : j;
				good &= buffer[j] == expected;
			}
			char what[64];
			snprintf(what, sizeof(what), "%zu bytes of %zu-byte values", length,
				sizes[i]);
			check(good, what);
		}
	}
}


template<typename Type>
static void
append(std::string& data, Type value, bool swapped)
{
	std::string bytes((const char*)&value, sizeof(value));
	if (swapped)
		bytes = std::string(bytes.rbegin(), bytes.rend());
	data += bytes;
}


/*!	A message with an int32 field "first" and a string field "second", whose
	item says that it is \a itemSize bytes long. It has 4 bytes.
*/
static std::string
old_message(int32 itemSize, bool swapped)
{
	std::string data;
	append<uint32>(data, 'FOB1', swapped);
	append<uint32>(data, 0, swapped);
		// the checksum
	append<int32>(data, 0, swapped);
		// the flattened size, not needed
	append<int32>(data, 'corr', swapped);
	append<uint8>(data, 0x01, swapped);

	// valid, mini data, fixed size, single item
	append<uint8>(data, 0x01 | 0x02 | 0x04 | 0x08, swapped);
	append<uint32>(data, B_INT32_TYPE, swapped);
	append<uint8>(data, 4, swapped);
	append<uint8>(data, 5, swapped);
	data += "first";
	append<int32>(data, 7, swapped);

	// valid, mini data, single item
	append<uint8>(data, 0x01 | 0x02 | 0x08, swapped);
	append<uint32>(data, B_STRING_TYPE, swapped);
	append<uint8>(data, 8, swapped);
	append<uint8>(data, 6, swapped);
	data += "second";
	append<int32>(data, itemSize, swapped);
	data.append("ab\0", 4);
	append<uint8>(data, 0, swapped);
	return data;
}


static void
test_message(bool swapped)
{
	const char* order = swapped ? "swapped" : "native";
	char what[96];

	for (int stream = 0; stream < 2; stream++) {
		for (int32 itemSize : { 3, 100, -1 }) {
			const std::string data = old_message(itemSize, swapped);
			BMessage message;
			message.AddInt32("before", 1);
			BMemoryIO io(data.data(), data.size());
			const status_t status = stream != 0 ? message.Unflatten(&io)
				: message.Unflatten(data.data(), data.size());
			snprintf(what, sizeof(what), "%s message, item size %d, %s: %#x",
				order, (int)itemSize, stream != 0 ? "stream" : "buffer",
				(unsigned)status);
			int32 first = 0;
			const char* second = NULL;
			if (itemSize == 3) {
				check(status == B_OK
					&& message.FindInt32("first", &first) == B_OK && first == 7
					&& message.FindString("second", &second) == B_OK
					&& strcmp(second, "ab") == 0, what);
			} else {
				check(status != B_OK && message.CountNames(B_ANY_TYPE) == 0,
					what);
			}
		}
	}
}


int
main()
{
	test_swap();
	test_message(false);
	test_message(true);
	if (sFailed == 0)
		printf("message adapter: all passed\n");
	return sFailed == 0 ? 0 : 1;
}
