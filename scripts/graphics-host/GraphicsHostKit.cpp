/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "GraphicsHostKit.h"

#include <algorithm>
#include <memory>


BApplication* be_app = NULL;

static std::mutex sWindowsLock;
static std::condition_variable& sWindowsChanged
	= *new std::condition_variable;
static std::vector<BWindow*>& sWindows = *new std::vector<BWindow*>;
	// these and the two below are never destroyed: the thread of a window may
	// outlive main()


struct semaphore {
	std::mutex				lock;
	std::condition_variable	changed;
	int32					count;
	bool					deleted;
};

static std::mutex sTablesLock;
typedef std::map<sem_id, std::shared_ptr<semaphore>> semaphore_map;
static semaphore_map& sSemaphores = *new semaphore_map;
static int32 sNextID = 1;

struct host_thread {
	thread_func				function;
	void*					data;
	std::thread				thread;
};

typedef std::map<thread_id, host_thread> thread_map;
static thread_map& sThreads = *new thread_map;


bigtime_t
system_time()
{
	return std::chrono::duration_cast<std::chrono::microseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count();
}


void
snooze(bigtime_t time)
{
	std::this_thread::sleep_for(std::chrono::microseconds(time));
}


void
debugger(const char* message)
{
	fprintf(stderr, "debugger: %s\n", message);
	abort();
}


static std::shared_ptr<semaphore>
find_sem(sem_id sem)
{
	std::lock_guard<std::mutex> _(sTablesLock);
	auto found = sSemaphores.find(sem);
	return found != sSemaphores.end() ? found->second : nullptr;
}


sem_id
create_sem(int32 count, const char*)
{
	auto created = std::make_shared<semaphore>();
	created->count = count;
	created->deleted = false;
	std::lock_guard<std::mutex> _(sTablesLock);
	sSemaphores[sNextID] = created;
	return sNextID++;
}


status_t
delete_sem(sem_id sem)
{
	auto found = find_sem(sem);
	if (found == nullptr)
		return B_BAD_SEM_ID;
	{
		std::lock_guard<std::mutex> _(found->lock);
		found->deleted = true;
		found->changed.notify_all();
	}
	std::lock_guard<std::mutex> _(sTablesLock);
	sSemaphores.erase(sem);
	return B_OK;
}


status_t
release_sem(sem_id sem)
{
	auto found = find_sem(sem);
	if (found == nullptr)
		debugger("release_sem() on a semaphore that is gone");
	std::lock_guard<std::mutex> _(found->lock);
	found->count++;
	found->changed.notify_one();
	return B_OK;
}


status_t
acquire_sem(sem_id sem)
{
	return acquire_sem_etc(sem, 1, B_ABSOLUTE_TIMEOUT, B_INFINITE_TIMEOUT);
}


status_t
acquire_sem_etc(sem_id sem, int32, uint32, bigtime_t timeout)
{
	auto found = find_sem(sem);
	if (found == nullptr)
		return B_BAD_SEM_ID;
	std::unique_lock<std::mutex> lock(found->lock);
	auto ready = [&] { return found->count > 0 || found->deleted; };
	if (timeout == B_INFINITE_TIMEOUT)
		found->changed.wait(lock, ready);
	else if (!found->changed.wait_until(lock,
			std::chrono::steady_clock::time_point(
				std::chrono::microseconds(timeout)), ready)) {
		return B_TIMED_OUT;
	}
	if (found->deleted)
		return B_BAD_SEM_ID;
	found->count--;
	return B_OK;
}


thread_id
spawn_thread(thread_func function, const char*, int32, void* data)
{
	std::lock_guard<std::mutex> _(sTablesLock);
	host_thread& thread = sThreads[sNextID];
	thread.function = function;
	thread.data = data;
	return sNextID++;
}


status_t
resume_thread(thread_id id)
{
	std::lock_guard<std::mutex> _(sTablesLock);
	host_thread& thread = sThreads[id];
	thread.thread = std::thread(thread.function, thread.data);
	return B_OK;
}


status_t
kill_thread(thread_id id)
{
	// only for one that was not resumed
	std::lock_guard<std::mutex> _(sTablesLock);
	sThreads.erase(id);
	return B_OK;
}


status_t
wait_for_thread(thread_id id, status_t* _result)
{
	std::thread thread;
	{
		std::lock_guard<std::mutex> _(sTablesLock);
		thread = std::move(sThreads[id].thread);
		sThreads.erase(id);
	}
	thread.join();
	*_result = B_OK;
	return B_OK;
}


// #pragma mark - BMessage


status_t
BMessage::AddInt32(const char* name, int32 value)
{
	fNumbers[name] = value;
	return B_OK;
}


status_t
BMessage::FindInt32(const char* name, int32* _value) const
{
	auto found = fNumbers.find(name);
	if (found == fNumbers.end())
		return B_NAME_NOT_FOUND;
	*_value = found->second;
	return B_OK;
}


status_t
BMessage::AddString(const char* name, const char* value)
{
	fStrings[name] = value;
	return B_OK;
}


status_t
BMessage::FindString(const char* name, const char** _value) const
{
	auto found = fStrings.find(name);
	if (found == fStrings.end())
		return B_NAME_NOT_FOUND;
	*_value = found->second.c_str();
	return B_OK;
}


// #pragma mark - BView


BView::BView(BRect frame, const char* name, uint32, uint32 flags)
	:
	fFrame(0, 0, frame.IntegerWidth(), frame.IntegerHeight()),
	fName(name),
	fFlags(flags),
	fHidden(0),
	fWindow(NULL)
{
}


BView::BView(const char* name, uint32 flags)
	:
	BView(BRect(0, 0, 99, 99), name, B_FOLLOW_ALL, flags)
{
}


BView::~BView()
{
	if (fWindow != NULL)
		debugger("Trying to delete a view that belongs to a window.");
}


bool
BView::IsHidden() const
{
	return fHidden > 0 || fWindow == NULL || fWindow.load()->IsHidden();
}


bool
BView::RemoveSelf()
{
	if (fWindow == NULL)
		return false;
	fWindow.load()->RemoveChild(this);
	return true;
}


status_t
BView::LockLooperWithTimeout(bigtime_t timeout)
{
	BWindow* window = fWindow;
	return window != NULL ? window->LockWithTimeout(timeout) : B_BAD_VALUE;
}


void
BView::UnlockLooper()
{
	fWindow.load()->Unlock();
}


// #pragma mark - BWindow


BWindow::BWindow(BRect frame, const char* title, int, uint32 flags)
	:
	queueFull(false),
	fFrame(0, 0, frame.IntegerWidth(), frame.IntegerHeight()),
	fTitle(title),
	fFlags(flags),
	fHidden(true),
	fMinimized(false),
	fOwner(std::thread::id()),
	fOwnerCount(0),
	fRunning(false)
{
	std::lock_guard<std::mutex> _(sWindowsLock);
	sWindows.push_back(this);
}


BWindow::~BWindow()
{
	while (!fViews.empty()) {
		BView* view = fViews.back();
		RemoveChild(view);
		delete view;
	}
}


BRect
BWindow::Bounds() const
{
	return fFrame;
}


bool
BWindow::Lock()
{
	fLock.lock();
	fOwner = std::this_thread::get_id();
	fOwnerCount++;
	return true;
}


status_t
BWindow::LockWithTimeout(bigtime_t timeout)
{
	if (!fLock.try_lock_for(std::chrono::microseconds(timeout)))
		return B_TIMED_OUT;
	fOwner = std::this_thread::get_id();
	fOwnerCount++;
	return B_OK;
}


void
BWindow::Unlock()
{
	if (--fOwnerCount == 0)
		fOwner = std::thread::id();
	fLock.unlock();
}


bool
BWindow::IsLocked() const
{
	return fOwner == std::this_thread::get_id();
}


void
BWindow::Show()
{
	Lock();
	fHidden = false;
	if (!fRunning) {
		fRunning = true;
		std::thread(&BWindow::_Loop, this).detach();
	}
	Unlock();
}


void
BWindow::Hide()
{
	fHidden = true;
}


void
BWindow::Minimize(bool minimize)
{
	fMinimized = minimize;
}


void
BWindow::AddChild(BView* view)
{
	Lock();
	fViews.push_back(view);
	view->fWindow = this;
	view->AttachedToWindow();
	Unlock();
}


void
BWindow::RemoveChild(BView* view)
{
	Lock();
	view->DetachedFromWindow();
	view->fWindow = NULL;
	fViews.erase(std::find(fViews.begin(), fViews.end(), view));
	Unlock();
}


void
BWindow::ResizeTo(float width, float height)
{
	Lock();
	fFrame = BRect(0, 0, width, height);
	for (BView* view : fViews) {
		view->fFrame = fFrame;
		if ((view->fFlags & B_FRAME_EVENTS) != 0)
			view->FrameResized(width, height);
	}
	Unlock();
}


void
BWindow::PostMessage(uint32 what)
{
	_Post(this, BMessage(what), 0);
}


status_t
BWindow::_Post(BHandler* handler, const BMessage& message, bigtime_t timeout)
{
	if (queueFull && handler != this) {
		snooze(timeout);
		return timeout > 0 ? B_TIMED_OUT : B_WOULD_BLOCK;
	}
	std::lock_guard<std::mutex> _(fQueueLock);
	fQueue.push_back({handler, message});
	fQueueChanged.notify_one();
	return B_OK;
}


void
BWindow::Quit()
{
	const bool last = (fFlags & B_QUIT_ON_WINDOW_CLOSE) != 0;
	delete this;
	if (last && be_app != NULL)
		be_app->PostMessage(B_QUIT_REQUESTED);
	std::lock_guard<std::mutex> _(sWindowsLock);
	sWindows.erase(std::find(sWindows.begin(), sWindows.end(), this));
	sWindowsChanged.notify_all();
}


void
BWindow::_Loop()
{
	while (true) {
		queued next;
		{
			std::unique_lock<std::mutex> lock(fQueueLock);
			fQueueChanged.wait(lock, [this] { return !fQueue.empty(); });
			next = fQueue.front();
			fQueue.pop_front();
		}
		Lock();
		if (next.handler == this && next.message.what == B_QUIT_REQUESTED) {
			if (QuitRequested()) {
				Unlock();
				Quit();
				return;
			}
		} else if (next.handler == this
			|| std::find(fViews.begin(), fViews.end(), next.handler)
				!= fViews.end()) {
			next.handler->MessageReceived(&next.message);
		}
		Unlock();
	}
}


status_t
BMessenger::SendMessage(BMessage* message, BHandler*, bigtime_t timeout) const
{
	if (fWindow == NULL)
		return B_BAD_PORT_ID;
	return fWindow->_Post(fHandler, *message, timeout);
}


// #pragma mark - BApplication


BApplication::BApplication(const char* signature)
	:
	fQuit(false),
	fSignature(signature)
{
	be_app = this;
}


BApplication::~BApplication()
{
	be_app = NULL;
}


void
BApplication::Run()
{
	{
		std::unique_lock<std::mutex> lock(fLock);
		fChanged.wait(lock, [this] { return fQuit; });
	}
	std::unique_lock<std::mutex> lock(sWindowsLock);
	for (BWindow* window : sWindows)
		window->PostMessage(B_QUIT_REQUESTED);
	sWindowsChanged.wait(lock, [] { return sWindows.empty(); });
}


void
BApplication::PostMessage(uint32)
{
	std::lock_guard<std::mutex> _(fLock);
	fQuit = true;
	fChanged.notify_all();
}
