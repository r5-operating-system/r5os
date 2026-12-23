// SPDX-License-Identifier: MIT
// Copyright 2026 R5 Operating System Contributors
//
// Quits applications while app_server is still closing their windows
// (GitHub #3933: "double free" in BTokenSpace::RemoveToken from
// ~ServerWindow, after the ServerApp and its view token space were gone).
//
// The driver starts many short-lived client teams (this program with
// --child). Each opens a few windows with a tree of nested views and then
// ends in one of four ways: a normal quit, closing its windows from other
// threads while the app quits, _exit() with the windows still open, or
// kill_team() from a drawing thread. A blocker team (--blocker) keeps
// app_server's desktop read lock busy with one long picture draw after
// another (about 4.5 s each), so the destructor of a closing window waits
// longer than the 3 s that ServerApp used to wait for it.
// An order team (--order) asks for the application order all the time, as
// the Deskbar's switcher does, while windows with the focus close (GitHub
// #4828: both waited for each other and the desktop stopped).
//
// PASS: app_server is the same team at the end, every client started,
// no client hung, the order team got answers to the end with each team in
// them once, and no ServerApp of a finished client is left
// after the blocker stopped.
//
// Build (scripts/build-stability-tests.sh):
//   x86_64-unknown-haiku-g++ -o app_quit_stress app_quit_stress.cpp -lbe
// Run: ./app_quit_stress [rounds] [parallel] [max-seconds] [--no-blocker]
//      ./app_quit_stress --workspaces <seconds>  (switches workspaces)

#include <Application.h>
#include <GradientLinear.h>
#include <InterfaceDefs.h>
#include <OS.h>
#include <image.h>
#include <Picture.h>
#include <View.h>
#include <Window.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>


static const char* kChildSignature = "application/x-vnd.R5-app-quit-stress";
static const char* kOrderSignature
	= "application/x-vnd.R5-app-quit-stress-order";
static const char* kBlockerSignature
	= "application/x-vnd.R5-app-quit-stress-blocker";


// libbe, private header interface/WindowInfo.h
namespace BPrivate {
status_t get_application_order(int32 workspace, team_id** _apps,
	int32* _count);
}


static team_id
find_app_server()
{
	team_info info;
	int32 cookie = 0;
	while (get_next_team_info(&cookie, &info) == B_OK) {
		if (strstr(info.args, "app_server") != NULL)
			return info.team;
	}
	return -1;
}


/*!	Counts the ServerApp threads of app_server ("a:<team>:...") for teams
	that no longer exist.
*/
static int32
count_stale_server_apps(team_id appServer)
{
	int32 stale = 0;
	thread_info info;
	int32 cookie = 0;
	while (get_next_thread_info(appServer, &cookie, &info) == B_OK) {
		if (strncmp(info.name, "a:", 2) != 0)
			continue;
		team_id client = (team_id)atol(info.name + 2);
		team_info teamInfo;
		if (client > 0 && get_team_info(client, &teamInfo) != B_OK) {
			printf("app_quit_stress: stale ServerApp thread %" B_PRId32
				" \"%s\"\n", info.thread, info.name);
			stale++;
		}
	}
	return stale;
}


// #pragma mark - child


class DrawView : public BView {
public:
	DrawView(BRect frame, const char* name, uint32 seed)
		:
		BView(frame, name, B_FOLLOW_ALL, B_WILL_DRAW)
	{
		rgb_color color = { (uint8)(seed * 13), (uint8)(seed * 29),
			(uint8)(seed * 71), 255 };
		SetViewColor(color);
	}

	void Draw(BRect)
	{
		SetHighColor(0, 0, 0);
		StrokeLine(Bounds().LeftTop(), Bounds().RightBottom());
		StrokeRect(Bounds());
	}
};


/*!	Adds \a depth levels of nested views, \a fanout children each. */
static void
add_view_tree(BView* parent, int depth, int fanout, uint32& seed)
{
	if (depth == 0)
		return;
	BRect bounds = parent->Bounds();
	float width = (bounds.Width() - 4) / fanout;
	for (int i = 0; i < fanout; i++) {
		BRect frame(2 + i * width, 2, 2 + (i + 1) * width - 2,
			bounds.bottom - 2);
		if (frame.Width() < 2 || frame.Height() < 2)
			return;
		DrawView* child = new DrawView(frame, "nested", seed++);
		parent->AddChild(child);
		add_view_tree(child, depth - 1, fanout, seed);
	}
}


static BWindow* sWindows[6];
static int32 sWindowCount = 0;


static status_t
close_window_thread(void* data)
{
	BWindow* window = (BWindow*)data;
	if (window->Lock())
		window->Quit();
	return B_OK;
}


static status_t
kill_after_draw_thread(void* data)
{
	uint32 seed = (uint32)(addr_t)data;
	bigtime_t until = system_time() + (seed % 50) * 1000;
	while (system_time() < until) {
		for (int32 i = 0; i < sWindowCount; i++) {
			if (sWindows[i]->Lock()) {
				sWindows[i]->ChildAt(0)->Invalidate();
				sWindows[i]->Unlock();
			}
		}
		snooze(1000);
	}
	// kill_team(B_CURRENT_TEAM) does nothing: there is no team 0
	thread_info info;
	get_thread_info(find_thread(NULL), &info);
	kill_team(info.team);
	return B_OK;
}


class ChildApp : public BApplication {
public:
	ChildApp(uint32 seed)
		:
		BApplication(kChildSignature),
		fSeed(seed)
	{
	}

	void ReadyToRun()
	{
		uint32 seed = fSeed;
		sWindowCount = 2 + seed % 4;
		for (int32 i = 0; i < sWindowCount; i++) {
			float x = 30 + (seed * 37) % 800;
			float y = 50 + (seed * 53) % 500;
			BRect frame(x, y, x + 200 + seed % 150, y + 120 + seed % 100);
			BWindow* window = new BWindow(frame, "app_quit_stress",
				B_TITLED_WINDOW_LOOK, B_NORMAL_WINDOW_FEEL,
				B_ASYNCHRONOUS_CONTROLS);
			DrawView* top = new DrawView(window->Bounds(), "top", seed);
			window->AddChild(top);
			// 3 levels of 3: 39 views under the top view
			add_view_tree(top, 3, 3, seed);
			window->Show();
			sWindows[i] = window;
			seed = seed * 1103515245 + 12345;
		}

		if (fSeed % 2 == 0) {
			// make sure app_server has the windows and all their views
			for (int32 i = 0; i < sWindowCount; i++) {
				if (sWindows[i]->Lock()) {
					sWindows[i]->Sync();
					sWindows[i]->Unlock();
				}
			}
		}

		switch ((fSeed / 2) % 4) {
			case 0:
				// normal quit: BApplication closes the windows
				PostMessage(B_QUIT_REQUESTED);
				break;
			case 1:
				// windows close from other threads while the app quits
				for (int32 i = 0; i < sWindowCount; i++) {
					resume_thread(spawn_thread(close_window_thread, "close",
						B_NORMAL_PRIORITY, sWindows[i]));
				}
				PostMessage(B_QUIT_REQUESTED);
				break;
			case 2:
				// the team goes with its windows still open: app_server
				// quits them itself
				_exit(0);
				break;
			default:
				// killed while drawing
				resume_thread(spawn_thread(kill_after_draw_thread, "killer",
					B_NORMAL_PRIORITY, (void*)(addr_t)fSeed));
				break;
		}
	}

	bool QuitRequested()
	{
		return true;
	}

private:
	uint32	fSeed;
};


// #pragma mark - blocker


class BlockerApp : public BApplication {
public:
	BlockerApp(bigtime_t target, int32 maxOps)
		:
		BApplication(kBlockerSignature),
		fTarget(target),
		fMaxOps(maxOps)
	{
	}

	void ReadyToRun()
	{
		fWindow = new BWindow(BRect(40, 40, 1000, 700),
			"app_quit_stress blocker", B_TITLED_WINDOW_LOOK, B_NORMAL_WINDOW_FEEL,
			0);
		fView = new BView(fWindow->Bounds(), "blocker", B_FOLLOW_ALL, 0);
		fWindow->AddChild(fView);
		fWindow->Show();
		resume_thread(spawn_thread(_Draw, "blocker draw", B_NORMAL_PRIORITY,
			this));
		// APP_QUIT_STRESS_MINIMIZE=1: hide and show the blocker window
		// again and again while its pictures play (audit A1-1 race run)
		if (getenv("APP_QUIT_STRESS_MINIMIZE") != NULL) {
			resume_thread(spawn_thread(_Minimize, "blocker minimize",
				B_NORMAL_PRIORITY, this));
		}
	}

private:
	BPicture* _Record(int32 count)
	{
		if (!fWindow->Lock())
			return NULL;
		BRect bounds = fView->Bounds();
		fView->BeginPicture(new BPicture);
		for (int32 i = 0; i < count; i++) {
			BGradientLinear gradient(bounds.LeftTop(), bounds.RightBottom());
			rgb_color a = { (uint8)(i * 7), 40, 200, 255 };
			rgb_color b = { 250, (uint8)(i * 11), 30, 255 };
			gradient.AddColor(a, 0);
			gradient.AddColor(b, 255);
			fView->FillRect(bounds, gradient);
			fView->SetPenSize(9);
			fView->SetHighColor(0, (uint8)(i * 3), 0);
			fView->StrokeEllipse(bounds.InsetByCopy(i % 200, i % 150));
		}
		BPicture* picture = fView->EndPicture();
		fWindow->Unlock();
		return picture;
	}

	bigtime_t _Play(BPicture* picture)
	{
		bigtime_t start = system_time();
		if (fWindow->Lock()) {
			fView->DrawPicture(picture, B_ORIGIN);
			fView->Sync();
			fWindow->Unlock();
		}
		return system_time() - start;
	}

	static status_t _Draw(void* data)
	{
		BlockerApp* app = (BlockerApp*)data;
		int32 count = 16;
		BPicture* picture = app->_Record(count);
		bigtime_t took = app->_Play(picture);
		while (took < app->fTarget && count < app->fMaxOps) {
			delete picture;
			count = took > 0 && took < app->fTarget / 8 ? count * 8 : count * 2;
			if (count > app->fMaxOps)
				count = app->fMaxOps;
			picture = app->_Record(count);
			took = app->_Play(picture);
		}
		printf("app_quit_stress: blocker draw of %" B_PRId32 " ops takes "
			"%.1f s\n", count, took / 1000000.0);
		fflush(stdout);
		while (true) {
			app->_Play(picture);
			// let the waiting windows through between two draws
			snooze(300000);
		}
		return B_OK;
	}

	static status_t _Minimize(void* data)
	{
		BlockerApp* app = (BlockerApp*)data;
		bool minimized = false;
		while (true) {
			snooze(1100000);
			minimized = !minimized;
			if (app->fWindow->Lock()) {
				app->fWindow->Minimize(minimized);
				app->fWindow->Unlock();
			}
		}
		return B_OK;
	}

	bigtime_t	fTarget;
	int32		fMaxOps;
	BWindow*	fWindow;
	BView*		fView;
};


// #pragma mark - order


/*!	Asks for the application order until \a stopSem is deleted or a wrong
	answer comes. Returns 0 when all answers were right.
*/
static int
run_order(sem_id stopSem)
{
	BApplication app(kOrderSignature);
	int32 asked = 0;
	while (true) {
		status_t status = acquire_sem_etc(stopSem, 1, B_RELATIVE_TIMEOUT, 0);
		if (status == B_BAD_SEM_ID)
			break;
		team_id* teams = NULL;
		int32 count = 0;
		status = BPrivate::get_application_order(-1, &teams, &count);
		if (status != B_OK) {
			printf("app_quit_stress: application order: %s\n",
				strerror(status));
			return 1;
		}
		for (int32 i = 0; i < count; i++) {
			for (int32 j = i + 1; j < count; j++) {
				if (teams[i] == teams[j]) {
					printf("app_quit_stress: team %" B_PRId32 " is twice in "
						"the application order\n", teams[i]);
					return 1;
				}
			}
		}
		free(teams);
		asked++;
	}
	printf("app_quit_stress: application order asked %" B_PRId32 " times\n",
		asked);
	return 0;
}


// #pragma mark - driver


/*!	Starts this program again as a new team, the way Tracker and Terminal
	start programs. Returns its main thread, which has the team's id.
*/
static thread_id
start_self(const char* self, const char* mode, const char* argument)
{
	const char* args[] = { self, mode, argument, NULL };
	thread_id thread = load_image(3, args, (const char**)environ);
	if (thread >= B_OK)
		resume_thread(thread);
	return thread;
}


/*!	Ends a team that start_self() started, and waits until it is gone. */
static void
stop_team(thread_id thread)
{
	kill_team(thread);
	status_t result;
	wait_for_thread(thread, &result);
}


int
main(int argc, char** argv)
{
	if (argc > 2 && strcmp(argv[1], "--child") == 0) {
		ChildApp app((uint32)strtoul(argv[2], NULL, 10));
		app.Run();
		return 0;
	}
	if (argc > 2 && strcmp(argv[1], "--workspaces") == 0) {
		// switches between workspace 1 and 2 for the given seconds, so
		// the Desktop hides and shows windows from another team (audit
		// A1-1 race run), then goes back to the first workspace
		BApplication app("application/x-vnd.r5-app-quit-stress-workspaces");
		int32 count = count_workspaces();
		if (count < 2)
			set_workspace_count(2);
		bigtime_t end = system_time() + atoll(argv[2]) * 1000000;
		int32 switches = 0;
		while (system_time() < end) {
			activate_workspace(++switches % 2);
			snooze(700000);
		}
		activate_workspace(0);
		snooze(500000);
		if (count < 2)
			set_workspace_count(count);
		printf("app_quit_stress: %" B_PRId32 " workspace switches\n",
			switches);
		return 0;
	}
	if (argc > 2 && strcmp(argv[1], "--order") == 0)
		return run_order(atoi(argv[2]));
	if (argc > 2 && strcmp(argv[1], "--blocker") == 0) {
		// APP_QUIT_STRESS_MAX_OPS caps the picture: under Skia a 2048-op
		// picture ran app_server out of memory (4 Dec 2026)
		const char* maxOps = getenv("APP_QUIT_STRESS_MAX_OPS");
		BlockerApp app(atoll(argv[2]) * 1000,
			maxOps != NULL ? atoi(maxOps) : 65536);
		app.Run();
		return 0;
	}

	int rounds = argc > 1 ? atoi(argv[1]) : 300;
	int parallel = argc > 2 ? atoi(argv[2]) : 4;
	int maxSeconds = argc > 3 ? atoi(argv[3]) : 900;
	bool useBlocker = !(argc > 4 && strcmp(argv[4], "--no-blocker") == 0);
	if (parallel < 1)
		parallel = 1;
	if (parallel > 32)
		parallel = 32;

	team_id appServer = find_app_server();
	if (appServer < 0) {
		printf("FAIL app_quit_stress: app_server not found\n");
		return 1;
	}

	thread_id blocker = -1;
	if (useBlocker) {
		blocker = start_self(argv[0], "--blocker", "4500");
		// let it calibrate its draw
		snooze(20000000);
	}

	sem_id orderStop = create_sem(0, "app_quit_stress order stop");
	char orderArgument[16];
	snprintf(orderArgument, sizeof(orderArgument), "%" B_PRId32, orderStop);
	thread_id order = start_self(argv[0], "--order", orderArgument);

	bigtime_t start = system_time();
	bigtime_t end = start + maxSeconds * 1000000LL;
	thread_id running[32];
	bigtime_t started[32];
	for (int i = 0; i < parallel; i++)
		running[i] = -1;

	int launched = 0;
	int finished = 0;
	int hung = 0;
	int failedStarts = 0;
	status_t firstStartError = B_OK;
	bool appServerGone = false;
	while ((launched < rounds || finished < launched) && !appServerGone) {
		for (int i = 0; i < parallel; i++) {
			if (running[i] > 0) {
				status_t result;
				status_t status = wait_for_thread_etc(running[i],
					B_RELATIVE_TIMEOUT, 0, &result);
				if (status != B_WOULD_BLOCK && status != B_TIMED_OUT
					&& status != B_INTERRUPTED) {
					running[i] = -1;
					finished++;
					if (finished % 25 == 0) {
						printf("app_quit_stress: %d teams done after %.0f s\n",
							finished, (system_time() - start) / 1000000.0);
						fflush(stdout);
					}
				} else if (system_time() - started[i] > 300000000LL) {
					printf("app_quit_stress: team %" B_PRId32 " hung for "
						"300 s\n", running[i]);
					stop_team(running[i]);
					running[i] = -1;
					finished++;
					hung++;
				}
			}
			if (running[i] < 0 && launched < rounds && system_time() < end) {
				char seed[16];
				snprintf(seed, sizeof(seed), "%d", launched * 7919 + 13);
				running[i] = start_self(argv[0], "--child", seed);
				started[i] = system_time();
				launched++;
				if (running[i] < B_OK) {
					// a client that could not start is a failure, not a
					// finished team
					if (failedStarts++ == 0)
						firstStartError = running[i];
					running[i] = -1;
				}
			}
		}
		if (launched >= rounds || system_time() >= end) {
			bool any = false;
			for (int i = 0; i < parallel; i++)
				any |= running[i] > 0;
			if (!any)
				break;
		}
		team_info info;
		if (get_team_info(appServer, &info) != B_OK)
			appServerGone = true;
		snooze(20000);
	}

	if (blocker >= B_OK)
		stop_team(blocker);

	// the order team must still get answers, and end by itself
	delete_sem(orderStop);
	bool orderOk = false;
	if (order >= B_OK) {
		status_t result = B_ERROR;
		status_t status = wait_for_thread_etc(order, B_RELATIVE_TIMEOUT,
			30000000, &result);
		orderOk = status == B_OK && result == 0;
		if (status == B_TIMED_OUT) {
			printf("app_quit_stress: the application order never came\n");
			stop_team(order);
		}
	}

	// every ServerApp of a finished client must end once nothing blocks
	int32 stale = 0;
	for (int i = 0; i < 30; i++) {
		snooze(1000000);
		if (find_app_server() != appServer)
			break;
		stale = count_stale_server_apps(appServer);
		if (stale == 0)
			break;
	}

	team_id appServerNow = find_app_server();
	bool pass = appServerNow == appServer && hung == 0 && stale == 0
		&& failedStarts == 0 && orderOk;
	printf("%s app_quit_stress: %d of %d teams in %.1f s, %d parallel, "
		"blocker %s, application order %s, failed starts %d (%s), "
		"hung %d, stale ServerApps %" B_PRId32 ", app_server %" B_PRId32 " -> %" B_PRId32 "\n",
		pass ? "PASS" : "FAIL", finished, launched,
		(system_time() - start) / 1000000.0, parallel, useBlocker ? "on" : "off",
		orderOk ? "ok" : "failed", failedStarts, strerror(firstStartError),
		hung, stale, appServer, appServerNow);
	fflush(stdout);
	return pass ? 0 : 1;
}
