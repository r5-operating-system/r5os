// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifndef LOCALE_HOST_REFERENCEABLE_H
#define LOCALE_HOST_REFERENCEABLE_H

#include <atomic>
#include <SupportDefs.h>

struct BReferenceable {
	BReferenceable() : fCount(1) {}
	virtual ~BReferenceable() {}
	void AcquireReference() { fCount++; }
	void ReleaseReference() { if (--fCount == 0) delete this; }
	std::atomic<int> fCount;
};

template<typename Type>
class BReference {
public:
	BReference() : fObject(NULL) {}
	BReference(const BReference& other) : fObject(NULL)
		{ SetTo(other.fObject); }
	~BReference() { Unset(); }
	void SetTo(Type* object, bool has = false)
	{
		if (object != NULL && !has)
			object->AcquireReference();
		Unset();
		fObject = object;
	}
	void Unset()
	{
		if (fObject != NULL)
			fObject->ReleaseReference();
		fObject = NULL;
	}
	bool IsSet() const { return fObject != NULL; }
	Type* Detach() { Type* object = fObject; fObject = NULL; return object; }
	Type* operator->() const { return fObject; }
	BReference& operator=(const BReference& other)
		{ SetTo(other.fObject); return *this; }
private:
	Type* fObject;
};

#endif
