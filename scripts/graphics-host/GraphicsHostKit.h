/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The few classes of libbe that the Graphics Kit and VulkanTeapot need, for
 * their test on a Linux host (scripts/test-vulkan-view.sh, and with the
 * decoder of FFmpeg scripts/test-media-encoder.sh). A window has a
 * thread and a lock as in R5, so what waits for what is the same.
 */
#ifndef GRAPHICS_HOST_KIT_H
#define GRAPHICS_HOST_KIT_H

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

typedef int8_t int8;
typedef uint8_t uint8;
typedef int32_t int32;
typedef uint32_t uint32;
typedef int64_t int64;
typedef uint64_t uint64;
typedef int32 status_t;
typedef int64 bigtime_t;
typedef int32 sem_id;
typedef int32 thread_id;
typedef uint32 perform_code;
typedef status_t (*thread_func)(void*);

#define B_PRId32	PRId32
#define B_PRId64	PRId64
#define B_COUNT_OF(a)	(sizeof(a) / sizeof(a[0]))
#define B_INFINITE_TIMEOUT	INT64_MAX

enum {
	B_GENERAL_ERROR_BASE = INT32_MIN,
	B_DEVICE_ERROR_BASE = B_GENERAL_ERROR_BASE + 0xa000,
	B_NO_MEMORY = B_GENERAL_ERROR_BASE,
	B_BAD_VALUE = B_GENERAL_ERROR_BASE + 5,
	B_NAME_NOT_FOUND = B_GENERAL_ERROR_BASE + 7,
	B_TIMED_OUT = B_GENERAL_ERROR_BASE + 9,
	B_INTERRUPTED,
	B_WOULD_BLOCK,
	B_NO_INIT = B_GENERAL_ERROR_BASE + 13,
	B_NOT_ALLOWED = B_GENERAL_ERROR_BASE + 15,
	B_BAD_PORT_ID = B_GENERAL_ERROR_BASE + 0x1100,
	B_BAD_SEM_ID = B_GENERAL_ERROR_BASE + 0x1000,
	B_NOT_SUPPORTED = B_GENERAL_ERROR_BASE + 0x7000,
	B_ERROR = -1,
	B_OK = 0
};

enum {
	B_ABSOLUTE_TIMEOUT = 1,
	B_NORMAL_PRIORITY = 10,
	B_DISPLAY_PRIORITY = 15,
	B_WILL_DRAW = 1,
	B_FRAME_EVENTS = 2,
	B_FOLLOW_ALL = 0,
	B_TITLED_WINDOW = 0,
	B_QUIT_ON_WINDOW_CLOSE = 1,
	B_ASYNCHRONOUS_CONTROLS = 2,
	B_QUIT_REQUESTED = '_QRQ'
};

typedef uint32 color_space;
enum { B_NO_COLOR_SPACE, B_GRAY8 = 2, B_RGB32 = 8, B_RGBA32 = 0x2008 };

bigtime_t system_time();
void snooze(bigtime_t time);
sem_id create_sem(int32 count, const char* name);
status_t delete_sem(sem_id sem);
status_t release_sem(sem_id sem);
status_t acquire_sem(sem_id sem);
status_t acquire_sem_etc(sem_id sem, int32 count, uint32 flags,
	bigtime_t timeout);
thread_id spawn_thread(thread_func function, const char* name, int32 priority,
	void* data);
status_t resume_thread(thread_id thread);
status_t kill_thread(thread_id thread);
status_t wait_for_thread(thread_id thread, status_t* _result);
void debugger(const char* message);

static inline int32
atomic_get(int32* value)
{
	return __atomic_load_n(value, __ATOMIC_SEQ_CST);
}

static inline int32
atomic_add(int32* value, int32 more)
{
	return __atomic_fetch_add(value, more, __ATOMIC_SEQ_CST);
}

static inline int64
atomic_add64(int64* value, int64 more)
{
	return __atomic_fetch_add(value, more, __ATOMIC_SEQ_CST);
}

static inline int64
atomic_get64(int64* value)
{
	return __atomic_load_n(value, __ATOMIC_SEQ_CST);
}

static inline int64
atomic_test_and_set64(int64* value, int64 now, int64 expected)
{
	__atomic_compare_exchange_n(value, &expected, now, false, __ATOMIC_SEQ_CST,
		__ATOMIC_SEQ_CST);
	return expected;
}

static inline int32
atomic_get_and_set(int32* value, int32 now)
{
	return __atomic_exchange_n(value, now, __ATOMIC_SEQ_CST);
}


class BLocker {
public:
								BLocker(const char* = NULL) {}

			bool				Lock() { fMutex.lock(); return true; }
			void				Unlock() { fMutex.unlock(); }

private:
			std::recursive_mutex fMutex;
};


class BAutolock {
public:
								BAutolock(BLocker& lock)
									:
									fLock(lock)
								{
									lock.Lock();
								}
								BAutolock(BLocker* lock)
									:
									BAutolock(*lock)
								{
								}
								~BAutolock() { fLock.Unlock(); }

private:
			BLocker&			fLock;
};


struct BPoint {
	float x, y;

	BPoint(float x = 0, float y = 0) : x(x), y(y) {}
};

const BPoint B_ORIGIN;


struct BRect {
	float left, top, right, bottom;

	BRect(float l = 0, float t = 0, float r = -1, float b = -1)
		:
		left(l), top(t), right(r), bottom(b)
	{
	}

	int32 IntegerWidth() const { return (int32)(right - left); }
	int32 IntegerHeight() const { return (int32)(bottom - top); }
	float Width() const { return right - left; }
	float Height() const { return bottom - top; }
	bool IsValid() const { return left <= right && top <= bottom; }

	bool operator==(const BRect& other) const
	{
		return left == other.left && top == other.top
			&& right == other.right && bottom == other.bottom;
	}
};


class BMessage {
public:
								BMessage(uint32 kind = 0) : what(kind) {}

			status_t			AddInt32(const char* name, int32 value);
			status_t			FindInt32(const char* name,
									int32* _value) const;
			status_t			AddString(const char* name, const char* value);
			status_t			FindString(const char* name,
									const char** _value) const;

			uint32				what;

private:
			std::map<std::string, int32> fNumbers;
			std::map<std::string, std::string> fStrings;
};


class BWindow;

class BHandler {
public:
	virtual						~BHandler() {}
	virtual	void				MessageReceived(BMessage*) {}
	virtual	status_t			Perform(perform_code, void*)
									{ return B_OK; }
};


class BBitmap {
public:
								BBitmap(BRect frame, color_space space)
									:
									fBounds(frame),
									fSpace(space),
									fBits((frame.IntegerWidth() + 1)
										* (frame.IntegerHeight() + 1))
								{
								}
			void*				Bits() const
									{ return (void*)fBits.data(); }
			bool				IsValid() const { return true; }
			status_t			InitCheck() const { return B_OK; }
			// Gray, the only one that a test converts.
			status_t			ImportBits(const BBitmap* bitmap)
								{
									if (bitmap->fSpace != B_GRAY8)
										return B_BAD_VALUE;
									const uint8* from = (const uint8*)bitmap->Bits();
									for (uint32& pixel : fBits)
										pixel = *from++ * 0x010101;
									return B_OK;
								}
			BRect				Bounds() const { return fBounds; }
			color_space			ColorSpace() const { return fSpace; }
			int32				BytesPerRow() const
									{ return (fBounds.IntegerWidth() + 1) * 4; }

private:
			BRect				fBounds;
			color_space			fSpace;
			std::vector<uint32>	fBits;
};


class BView : public BHandler {
public:
								BView(BRect frame, const char* name, uint32,
									uint32 flags);
								BView(const char* name, uint32 flags);
	virtual						~BView();

	virtual	void				AttachedToWindow() {}
	virtual	void				DetachedFromWindow() {}
	virtual	void				FrameResized(float, float) {}
	virtual	void				Draw(BRect) {}
	virtual	void				Show() { fHidden--; }
	virtual	void				Hide() { fHidden++; }

			bool				IsHidden() const;
			BWindow*			Window() const { return fWindow; }
			const char*			Name() const { return fName.c_str(); }
			BRect				Bounds() const { return fFrame; }
			bool				RemoveSelf();
			void				Invalidate() {}
			void				DrawBitmap(BBitmap*, BRect) {}
			status_t			LockLooperWithTimeout(bigtime_t timeout);
			void				UnlockLooper();

private:
	friend class BWindow;

			BRect				fFrame;
			std::string			fName;
			uint32				fFlags;
			std::atomic<int32>	fHidden;
			std::atomic<BWindow*> fWindow;
};


class BWindow : public BHandler {
public:
								BWindow(BRect frame, const char* title, int,
									uint32 flags);
	virtual						~BWindow();

	virtual	bool				QuitRequested() { return true; }
	virtual	void				MessageReceived(BMessage*) {}
	virtual	void				Show();
			void				Hide();
			void				Minimize(bool minimize);
			bool				IsMinimized() const { return fMinimized; }
			bool				IsHidden() const { return fHidden; }
			void				SetTitle(const char* title) { fTitle = title; }
			const char*			Title() const { return fTitle.c_str(); }
			BRect				Bounds() const;
			void				ResizeTo(float width, float height);

			bool				Lock();
			status_t			LockWithTimeout(bigtime_t timeout);
			void				Unlock();
			bool				IsLocked() const;

			void				AddChild(BView* view);
			void				RemoveChild(BView* view);

			void				PostMessage(uint32 what);
	// Locked. The window is gone afterwards, as in R5.
			void				Quit();

			// For the test: the queue takes no messages.
			std::atomic<bool>	queueFull;

private:
	friend class BMessenger;

	struct queued {
			BHandler*			handler;
			BMessage			message;
	};

			status_t			_Post(BHandler* handler,
									const BMessage& message, bigtime_t timeout);
			void				_Loop();

			BRect				fFrame;
			std::string			fTitle;
			uint32				fFlags;
			std::atomic<bool>	fHidden;
			std::atomic<bool>	fMinimized;
			std::recursive_timed_mutex fLock;
			std::atomic<std::thread::id> fOwner;
			int32				fOwnerCount;
			std::vector<BView*>	fViews;
			std::mutex			fQueueLock;
			std::condition_variable fQueueChanged;
			std::deque<queued>	fQueue;
			bool				fRunning;
};


class BMessenger {
public:
								BMessenger() : fHandler(NULL), fWindow(NULL) {}
								BMessenger(BView* view)
									:
									fHandler(view), fWindow(view->Window())
								{
								}
								BMessenger(BWindow* window)
									:
									fHandler(window), fWindow(window)
								{
								}

			status_t			SendMessage(BMessage* message, BHandler*,
									bigtime_t timeout) const;

private:
			BHandler*			fHandler;
			BWindow*			fWindow;
};


enum alert_width { B_WIDTH_AS_USUAL };
enum alert_type { B_STOP_ALERT };

class BAlert {
public:
								BAlert(const char*, const char* text,
									const char*, const char*, const char*,
									alert_width, alert_type)
								{
									fprintf(stderr, "%s\n", text);
								}
			int32				Go() { return 0; }
};


class BApplication {
public:
								BApplication(const char* signature);
								~BApplication();

			const char*			Signature() const { return fSignature; }

			void				Run();
			void				PostMessage(uint32 what);
			void				WindowClosed();

private:
			std::mutex			fLock;
			std::condition_variable fChanged;
			bool				fQuit;
			const char*			fSignature;
};

extern BApplication* be_app;

#endif	// GRAPHICS_HOST_KIT_H
