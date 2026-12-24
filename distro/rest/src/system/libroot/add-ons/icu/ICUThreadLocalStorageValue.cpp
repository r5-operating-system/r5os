/*
 * Copyright 2011, Oliver Tappe, zooey@hirschkaefer.de.
 * Distributed under the terms of the MIT License.
 */


#include "ICUThreadLocalStorageValue.h"

#include <new>

#include <unicode/ucnv.h>


namespace BPrivate {
namespace Libroot {


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The values of every thread and every backend, under ICUDataLocker.
static ICUThreadLocalStorageValue* sValues;
// SPDX-SnippetEnd


ICUThreadLocalStorageValue::ICUThreadLocalStorageValue()
	: converter(NULL)
{
	charset[0] = '\0';
}


ICUThreadLocalStorageValue::~ICUThreadLocalStorageValue()
{
	if (converter != NULL)
		ucnv_close(converter);
}


status_t
ICUThreadLocalStorageValue::GetInstanceForKey(pthread_key_t tlsKey,
	ICUThreadLocalStorageValue*& instanceOut)
{
	ICUThreadLocalStorageValue* tlsValue = NULL;
	void* value = pthread_getspecific(tlsKey);
	if (value == NULL) {
		tlsValue = new (std::nothrow) ICUThreadLocalStorageValue();
		if (tlsValue == NULL)
			return B_NO_MEMORY;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (pthread_setspecific(tlsKey, tlsValue) != 0) {
			delete tlsValue;
			return B_ERROR;
		}
		tlsValue->key = tlsKey;
		tlsValue->thread = pthread_self();
		ICUDataLocker locker;
		tlsValue->next = sValues;
		sValues = tlsValue;
		// SPDX-SnippetEnd
	} else
		tlsValue = static_cast<ICUThreadLocalStorageValue*>(value);

	instanceOut = tlsValue;

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
ICUThreadLocalStorageValue::DeleteForThread(void* value)
{
	// DeleteKey() may have been faster, and then the memory can already be
	// the value of another thread. So look before touching it.
	ICUThreadLocalStorageValue* found = NULL;
	{
		ICUDataLocker locker;
		ICUThreadLocalStorageValue** link = &sValues;
		while (*link != NULL && *link != value)
			link = &(*link)->next;
		if (*link != NULL && pthread_equal((*link)->thread, pthread_self())) {
			found = *link;
			*link = found->next;
		}
	}
	delete found;
}


void
ICUThreadLocalStorageValue::DeleteKey(pthread_key_t tlsKey)
{
	// Take the values out first: after pthread_key_delete() another backend
	// can get the same key.
	ICUThreadLocalStorageValue* mine = NULL;
	{
		ICUDataLocker locker;
		ICUThreadLocalStorageValue** link = &sValues;
		while (*link != NULL) {
			ICUThreadLocalStorageValue* value = *link;
			if (value->key == tlsKey) {
				*link = value->next;
				value->next = mine;
				mine = value;
			} else
				link = &value->next;
		}
	}
	pthread_key_delete(tlsKey);

	while (mine != NULL) {
		ICUThreadLocalStorageValue* next = mine->next;
		delete mine;
		mine = next;
	}
}
// SPDX-SnippetEnd


}	// namespace Libroot
}	// namespace BPrivate
