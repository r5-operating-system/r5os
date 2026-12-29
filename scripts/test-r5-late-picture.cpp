/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 *
 * The picture that waits for a busy window (distro/mesa/wsi/r5_late_picture.h,
 * #6316), with real threads and locks. Acquire() and Present() below are the
 * copy path of wsi_common_haiku.cpp, without Vulkan and without Haiku.
 *
 * With --today a present that finds the window busy forgets the picture, as
 * the driver did before. The first test has to fail then.
 */

#include "r5_late_picture.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

static bool gToday = false;
static std::atomic<int> gFailures{0};

#define CHECK(condition, ...) \
	do { \
		if (!(condition)) { \
			gFailures++; \
			printf("FAIL line %d: ", __LINE__); \
			printf(__VA_ARGS__); \
			printf("\n"); \
		} \
	} while (0)


/*!	A BWindow as the driver sees it: a lock with a timeout that its owner can
	take again, and what is on the view.
*/
class Window {
public:
	bool Lock(milliseconds timeout)
	{
		std::unique_lock<std::mutex> lock(fLock);
		const std::thread::id self = std::this_thread::get_id();
		if (!fFree.wait_until(lock, std::chrono::system_clock::now() + timeout,
				[&] { return fGone || fCount == 0 || fOwner == self; }) || fGone) {
			return false;
		}
		fOwner = self;
		fCount++;
		return true;
	}

	void Unlock()
	{
		std::lock_guard<std::mutex> lock(fLock);
		if (--fCount == 0)
			fOwner = {};
		fFree.notify_all();
	}

	void Close()
	{
		std::lock_guard<std::mutex> lock(fLock);
		fGone = true;
		fFree.notify_all();
	}

	bool IsGone()
	{
		std::lock_guard<std::mutex> lock(fLock);
		return fGone;
	}

	// The next two need the lock of the window.
	void Show(int picture)
	{
		CHECK(picture > shown, "picture %d came after %d", picture, shown.load());
		shown = picture;
		count++;
	}

	std::atomic<int>	shown{0};
	std::atomic<int>	count{0};

private:
	std::mutex				fLock;
	std::condition_variable	fFree;
	std::thread::id			fOwner;
	int						fCount = 0;
	bool					fGone = false;
};


/*!	The parts of struct r5_swapchain that the copy path uses. */
class Chain {
public:
	struct Image {
		bool	held = false;
		int		drawn = 0;
			// what the program drew
		int		bitmap = 0;
			// the copy in the BBitmap; not guarded, so TSan sees a mistake
	};

	Chain(Window& window, int count)
		:
		window(window),
		images(count)
	{
		pthread_mutex_init(&mutex, NULL);
		pthread_cond_init(&freed, NULL);
		static const r5_late_ops kCalls = {_Lock, _Unlock, _Show, _Release};
		r5_late_init(&late, &kCalls, this, &mutex);
	}

	~Chain()
	{
		r5_late_finish(&late);
		CHECK(late.waiting < 0, "a picture still waits");
		pthread_cond_destroy(&freed);
		pthread_mutex_destroy(&mutex);
	}

	/*!	r5_acquire_next_image(). -1 after the timeout. */
	int Acquire(milliseconds timeout)
	{
		const auto until = std::chrono::system_clock::now() + timeout;
		const auto since = until.time_since_epoch();
		timespec deadline;
		deadline.tv_sec
			= std::chrono::duration_cast<std::chrono::seconds>(since).count();
		deadline.tv_nsec = std::chrono::duration_cast<std::chrono::nanoseconds>(
			since).count() % 1000000000;

		pthread_mutex_lock(&mutex);
		int found = -1;
		while (true) {
			const int count = (int)images.size();
			for (int n = 0; n < count && found < 0; n++) {
				const int i = (next + n) % count;
				if (!images[i].held && onView != i)
					found = i;
			}
			if (found >= 0) {
				images[found].held = true;
				break;
			}
			found = r5_late_take(&late);
			if (found >= 0) {
				CHECK(images[found].held, "a picture waits that nobody holds");
				break;
			}
			if (pthread_cond_timedwait(&freed, &mutex, &deadline) != 0)
				break;
		}
		pthread_mutex_unlock(&mutex);
		return found;
	}

	/*!	r5_queue_present(). 0, or an error. */
	int Present(int index, int picture)
	{
		Image& image = images[index];
		image.drawn = picture;
		image.bitmap = picture;
		if (!window.Lock(kRefresh)) {
			if (window.IsGone() || gToday) {
				_ReleaseLocked(index);
				return window.IsGone() ? ENXIO : 0;
			}
			const int error = r5_late_keep(&late, index);
			if (error != 0)
				_ReleaseLocked(index);
			else {
				pthread_mutex_lock(&mutex);
				pthread_cond_broadcast(&freed);
				pthread_mutex_unlock(&mutex);
			}
			return error;
		}
		_Show(this, index);
		pthread_mutex_lock(&mutex);
		const int older = r5_late_take(&late);
		if (older >= 0)
			_Release(this, older);
		pthread_mutex_unlock(&mutex);
		window.Unlock();
		_ReleaseLocked(index);
		return 0;
	}

	int Draw(int picture)
	{
		const int index = Acquire(milliseconds(5000));
		CHECK(index >= 0, "no image for picture %d", picture);
		return index < 0 ? ETIMEDOUT : Present(index, picture);
	}

	int Held()
	{
		pthread_mutex_lock(&mutex);
		int count = 0;
		for (const Image& image : images)
			count += image.held;
		pthread_mutex_unlock(&mutex);
		return count;
	}

	static constexpr milliseconds	kRefresh{16};

	Window&					window;
	std::vector<Image>		images;
	pthread_mutex_t			mutex;
	pthread_cond_t			freed;
	r5_late_picture			late;
	int						next = 0;
	int						onView = -1;
	// Called by the thread, at two moments that are hard to hit.
	std::function<void()>	whenLocked;
	std::function<void()>	whenShown;

private:
	void _ReleaseLocked(int index)
	{
		pthread_mutex_lock(&mutex);
		_Release(this, index);
		pthread_mutex_unlock(&mutex);
	}

	static r5_late_window _Lock(void* cookie)
	{
		Chain* chain = (Chain*)cookie;
		if (chain->window.Lock(kRefresh)) {
			if (chain->whenLocked)
				chain->whenLocked();
			return R5_LATE_LOCKED;
		}
		return chain->window.IsGone() ? R5_LATE_GONE : R5_LATE_BUSY;
	}

	static void _Unlock(void* cookie)
	{
		((Chain*)cookie)->window.Unlock();
	}

	static void _Show(void* cookie, uint32_t index)
	{
		Chain* chain = (Chain*)cookie;
		Image& image = chain->images[index];
		CHECK(image.bitmap == image.drawn, "image %u was drawn again", index);
		chain->window.Show(image.bitmap);
		pthread_mutex_lock(&chain->mutex);
		CHECK(image.held, "image %u is shown and free", index);
		chain->onView = index;
		chain->next = (index + 1) % chain->images.size();
		pthread_mutex_unlock(&chain->mutex);
		if (chain->whenShown)
			chain->whenShown();
	}

	static void _Release(void* cookie, uint32_t index)
	{
		Chain* chain = (Chain*)cookie;
		CHECK(chain->images[index].held, "image %u is given back twice", index);
		chain->images[index].held = false;
		pthread_cond_broadcast(&chain->freed);
	}
};


static bool
wait_for(const std::function<bool()>& done)
{
	const auto until = Clock::now() + milliseconds(3000);
	while (!done()) {
		if (Clock::now() > until)
			return false;
		std::this_thread::sleep_for(milliseconds(1));
	}
	return true;
}


/*!	The program draws one picture while the window is busy. */
static void
test_once()
{
	Window window;
	Chain chain(window, 2);
	CHECK(chain.Draw(1) == 0, "the first picture");
	window.Lock(milliseconds(1000));
	std::thread program([&] {
		CHECK(chain.Draw(2) == 0, "the present");
	});
	program.join();
	CHECK(window.shown == 1, "shown without the lock");
	std::this_thread::sleep_for(3 * Chain::kRefresh);
	window.Unlock();
	CHECK(wait_for([&] { return window.shown == 2; }),
		"the only picture is not on the screen: %d", window.shown.load());
	CHECK(gToday || wait_for([&] { return chain.Held() == 0; }), "still held");
}


/*!	Newer pictures take the place of the one that waits. */
static void
test_newer()
{
	for (int images = 2; images <= 3; images++) {
		Window window;
		Chain chain(window, images);
		chain.Draw(1);
		window.Lock(milliseconds(1000));
		std::thread program([&] {
			for (int picture = 2; picture <= 6; picture++)
				CHECK(chain.Draw(picture) == 0, "present %d", picture);
		});
		program.join();
		window.Unlock();
		CHECK(wait_for([&] { return window.shown == 6; }), "not the last one");
		CHECK(window.count == 2, "%d pictures shown", window.count.load());
		CHECK(chain.Draw(7) == 0 && window.shown == 7, "one after that");
	}
}


/*!	Both images are in use and the program waits for one. A picture that comes
	to wait for the window then is what it gets.
*/
static void
test_blocked_acquire()
{
	Window window;
	Chain chain(window, 2);
	chain.Draw(1);
	const int second = chain.Acquire(milliseconds(0));
	CHECK(second >= 0 && chain.Acquire(milliseconds(0)) < 0, "an image too many");
	window.Lock(milliseconds(1000));
	int got = -1;
	std::thread other([&] { got = chain.Acquire(milliseconds(3000)); });
	std::thread program([&] {
		std::this_thread::sleep_for(milliseconds(20));
		CHECK(chain.Present(second, 2) == 0, "the present");
	});
	program.join();
	other.join();
	CHECK(got == second, "the acquire got %d", got);
	window.Unlock();
	std::this_thread::sleep_for(3 * Chain::kRefresh);
	CHECK(window.shown == 1, "a picture that was taken back is shown");
	if (got >= 0)
		CHECK(chain.Present(got, 3) == 0 && window.shown == 3, "the newer one");
}


/*!	The window's own thread destroys the swapchain, with the window locked. */
static void
test_destroy_locked()
{
	Window window;
	{
		Chain chain(window, 2);
		chain.Draw(1);
		window.Lock(milliseconds(1000));
		std::thread([&] { chain.Draw(2); }).join();
		const auto start = Clock::now();
		r5_late_stop(&chain.late);
		CHECK(Clock::now() - start < milliseconds(1000), "it hangs");
		CHECK(chain.Held() == 0, "an image is still held");
		int error = 0;
		std::thread([&] { error = chain.Draw(3); }).join();
		CHECK(error == ECANCELED, "a present after the end: %d", error);
	}
	window.Unlock();
	std::this_thread::sleep_for(2 * Chain::kRefresh);
	CHECK(window.shown == 1, "shown after the end");
}


/*!	A new swapchain takes over while a picture of the old one waits. */
static void
test_replaced()
{
	Window window;
	Chain old(window, 2);
	old.Draw(1);
	window.Lock(milliseconds(1000));
	std::thread([&] { old.Draw(2); }).join();
	r5_late_stop(&old.late);
	Chain chain(window, 2);
	std::thread([&] { chain.Draw(3); }).join();
	window.Unlock();
	CHECK(wait_for([&] { return window.shown == 3; }), "not the new one");
	std::this_thread::sleep_for(2 * Chain::kRefresh);
	CHECK(window.count == 2, "the old one was shown too");
}


/*!	The window goes away while a picture waits for it. */
static void
test_window_gone()
{
	Window window;
	Chain chain(window, 2);
	chain.Draw(1);
	window.Lock(milliseconds(1000));
	std::thread([&] { chain.Draw(2); }).join();
	CHECK(chain.Held() == 1, "nothing waits");
	window.Close();
	CHECK(wait_for([&] { return chain.Held() == 0; }), "the image stays held");
	CHECK(window.shown == 1, "shown in a window that is gone");
	CHECK(chain.Draw(3) == ENXIO, "the next present does not say it");
}


/*!	The program takes the picture back when the thread has the window already,
	but has not looked yet which picture waits.
*/
static void
test_taken_back()
{
	Window window;
	Chain chain(window, 2);
	chain.Draw(1);
	std::atomic<int> taken{-1};
	chain.whenLocked = [&] {
		if (taken < 0)
			taken = chain.Acquire(milliseconds(0));
	};
	window.Lock(milliseconds(1000));
	std::thread([&] { chain.Draw(2); }).join();
	window.Unlock();
	CHECK(wait_for([&] { return taken >= 0; }), "nothing to take back");
	std::this_thread::sleep_for(2 * Chain::kRefresh);
	CHECK(window.shown == 1, "the picture is shown while it is drawn again");
	CHECK(chain.Held() == 1, "the image is free while it is drawn again");
	if (taken >= 0)
		CHECK(chain.Present(taken, 3) == 0 && window.shown == 3, "the newer one");
}


/*!	One moment later the picture is being shown, and it is not to be had. */
static void
test_too_late_to_take()
{
	Window window;
	Chain chain(window, 2);
	chain.Draw(1);
	const int before = chain.onView;
	std::atomic<int> answer{-2};
	window.Lock(milliseconds(1000));
	std::thread([&] { chain.Draw(2); }).join();
	chain.whenShown = [&] { answer = chain.Acquire(milliseconds(0)); };
	window.Unlock();
	CHECK(wait_for([&] { return answer != -2; }), "it is not shown");
	CHECK(answer == before, "the acquire got %d, not the old picture's image",
		answer.load());
	CHECK(window.shown == 2, "another picture is shown");
	CHECK(wait_for([&] { return chain.Held() == 1; }), "still held");
}


/*!	A window that is busy at any moment, and swapchains that come and go. */
static void
test_random(unsigned seed)
{
	std::mt19937 random(seed);
	Window window;
	std::atomic<bool> done{false};
	std::thread owner([&] {
		std::mt19937 busy(seed + 1);
		while (!done) {
			if (window.Lock(milliseconds(1000))) {
				std::this_thread::sleep_for(milliseconds(busy() % 40));
				window.Unlock();
			}
			std::this_thread::sleep_for(std::chrono::microseconds(busy() % 3000));
		}
	});
	int picture = 0;
	Chain* chain = NULL;
	for (int round = 0; round < 6; round++) {
		if (chain != NULL)
			r5_late_stop(&chain->late);
		Chain* newer = new Chain(window, 2 + random() % 2);
		delete chain;
		chain = newer;
		const int count = 1 + random() % 12;
		for (int i = 0; i < count; i++) {
			CHECK(chain->Draw(++picture) == 0, "present %d", picture);
			if (random() % 4 == 0)
				std::this_thread::sleep_for(milliseconds(random() % 25));
		}
		if (random() % 2 == 0) {
			CHECK(wait_for([&] { return window.shown == picture; }),
				"seed %u: %d is not on the screen, %d is", seed, picture,
				window.shown.load());
		}
	}
	CHECK(wait_for([&] { return window.shown == picture; }),
		"seed %u: the last picture %d is not on the screen", seed, picture);
	done = true;
	owner.join();
	delete chain;
}


int
main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	gToday = argc > 1 && strcmp(argv[1], "--today") == 0;
	test_once();
	if (!gToday) {
		test_newer();
		test_blocked_acquire();
		test_destroy_locked();
		test_replaced();
		test_window_gone();
		test_taken_back();
		test_too_late_to_take();
		std::vector<std::thread> threads;
		for (unsigned seed = 1; seed <= 24; seed++)
			threads.emplace_back(test_random, seed);
		for (std::thread& thread : threads)
			thread.join();
	}
	if (gFailures != 0) {
		printf("%d failures\n", gFailures.load());
		return 1;
	}
	printf("ok late picture\n");
	return 0;
}
