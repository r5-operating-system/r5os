/*
 * Copyright 2010, Oliver Tappe, zooey@hirschkaefer.de.
 * Distributed under the terms of the MIT License.
 */


#include "LocaleBackend.h"
#include "LocaleInternal.h"

#include <dlfcn.h>
#include <string.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <libroot_private.h>
#include <locks.h>
// SPDX-SnippetEnd


namespace BPrivate {
namespace Libroot {


LocaleBackend* gGlobalLocaleBackend = NULL;
LocaleDataBridge gGlobalLocaleDataBridge = LocaleDataBridge(true);


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
typedef LocaleBackend* (*create_instance_t)();
typedef void (*destroy_instance_t)(LocaleBackend*);
typedef void (*fork_t)(int);
static create_instance_t sCreateInstanceFunc = NULL;
static destroy_instance_t sDestroyInstanceFunc = NULL;
static fork_t sForkFunc = NULL;


// Loading happens once, also when it fails. The pointers above and
// gGlobalLocaleBackend are stored last, so whoever sees one can use it.
static mutex sLoadLock = MUTEX_INITIALIZER("load locale backend");
static bool sFunctionsLoaded = false;
static bool sBackendLoaded = false;

static mutex sSetLocaleLock = MUTEX_INITIALIZER("setlocale");
static fork_t sForkFuncAtFork;


/*!	sLoadLock must be held. */
static void
LoadFunctions()
{
	if (sFunctionsLoaded)
		return;

	void* image = dlopen("libroot-addon-icu.so", RTLD_LAZY);
	if (image != NULL) {
		create_instance_t create
			= (create_instance_t)dlsym(image, "CreateInstance");
		destroy_instance_t destroy
			= (destroy_instance_t)dlsym(image, "DestroyInstance");
		fork_t forkFunc = (fork_t)dlsym(image, "LocaleAddOnFork");
		if (create != NULL && destroy != NULL && forkFunc != NULL) {
			// The locks are not free when this is a child, and its parent
			// had just loaded the add-on: see __locale_after_fork_child().
			forkFunc(LOCALE_FORK_REINIT);
			__atomic_store_n(&sForkFunc, forkFunc, __ATOMIC_RELEASE);
			__atomic_store_n(&sDestroyInstanceFunc, destroy, __ATOMIC_RELEASE);
			__atomic_store_n(&sCreateInstanceFunc, create, __ATOMIC_RELEASE);
		} else
			dlclose(image);
	}
	sFunctionsLoaded = true;
}


SetLocaleLocker::SetLocaleLocker()
{
	mutex_lock(&sSetLocaleLock);
}


SetLocaleLocker::~SetLocaleLocker()
{
	mutex_unlock(&sSetLocaleLock);
}


/*!	fork() and vfork() call these directly, like the heap's: the child must
	not get a locale that another thread was halfway setting (issue #5620).
	The order of the locks is setlocale(), time zone, the add-on's own, heap.
	Nothing may register a fork hook while it holds one of them: fork() holds
	the lock of the hooks here.

	sLoadLock is not among them, since the runtime loader's lock is taken
	under it. A child that is forked while the add-on is loaded for the first
	time asks for it again, but the runtime loader can then give it an image
	that is only half loaded: fork() does not wait for the loader.
*/
extern "C" void
__locale_before_fork(void)
{
	mutex_lock(&sSetLocaleLock);
	__time_zone_before_fork();
	sForkFuncAtFork = __atomic_load_n(&sForkFunc, __ATOMIC_ACQUIRE);
	if (sForkFuncAtFork != NULL)
		sForkFuncAtFork(LOCALE_FORK_LOCK);
}


extern "C" void
__locale_after_fork_parent(void)
{
	if (sForkFuncAtFork != NULL)
		sForkFuncAtFork(LOCALE_FORK_UNLOCK);
	__time_zone_after_fork_parent();
	mutex_unlock(&sSetLocaleLock);
}


extern "C" void
__locale_after_fork_child(void)
{
	mutex_init(&sLoadLock, "load locale backend");
	if (sForkFuncAtFork != NULL)
		sForkFuncAtFork(LOCALE_FORK_REINIT);
	else {
		sForkFunc = NULL;
		sDestroyInstanceFunc = NULL;
		sCreateInstanceFunc = NULL;
		gGlobalLocaleBackend = NULL;
		sFunctionsLoaded = false;
		sBackendLoaded = false;
	}
	__time_zone_after_fork_child();
	mutex_init(&sSetLocaleLock, "setlocale");
}
// SPDX-SnippetEnd


LocaleBackend::~LocaleBackend()
{
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
LocaleBackend::LoadBackend()
{
	if (gGlobalLocaleBackend == NULL) {
		mutex_lock(&sLoadLock);
		if (!sBackendLoaded) {
			LoadFunctions();
			LocaleBackend* backend = NULL;
			if (sCreateInstanceFunc != NULL)
				backend = sCreateInstanceFunc();
			if (backend != NULL)
				backend->Initialize(&gGlobalLocaleDataBridge);
			__atomic_store_n(&gGlobalLocaleBackend, backend, __ATOMIC_RELEASE);
			sBackendLoaded = true;
		}
		mutex_unlock(&sLoadLock);
	}

	return gGlobalLocaleBackend != NULL ? B_OK : B_ERROR;
}


status_t
LocaleBackend::CreateBackend(LocaleBackend*& backendOut)
{
	mutex_lock(&sLoadLock);
	LoadFunctions();
	create_instance_t create = sCreateInstanceFunc;
	mutex_unlock(&sLoadLock);

	if (create != NULL) {
		backendOut = create();
		return backendOut != NULL ? B_OK : B_NO_MEMORY;
	}

	backendOut = NULL;
	return B_MISSING_LIBRARY;
}
// SPDX-SnippetEnd


void
LocaleBackend::DestroyBackend(LocaleBackend* instance)
{
	if (sDestroyInstanceFunc != NULL)
		sDestroyInstanceFunc(instance);
}


LocaleBackendData*
GetCurrentLocaleInfo()
{
	return GetCurrentThreadLocale()->threadLocaleInfo;
}


void
SetCurrentLocaleInfo(LocaleBackendData* newLocale)
{
	GetCurrentThreadLocale()->threadLocaleInfo = newLocale;
}


LocaleBackend*
GetCurrentLocaleBackend()
{
	LocaleBackendData* info = GetCurrentThreadLocale()->threadLocaleInfo;
	if (info != NULL && info->backend != NULL)
		return info->backend;

	return gGlobalLocaleBackend;
}


}	// namespace Libroot
}	// namespace BPrivate
