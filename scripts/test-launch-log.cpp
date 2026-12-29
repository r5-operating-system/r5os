/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

/*
 * Host test for the log of launch_daemon (issue #5840): an item outlives the
 * job and the event it is about, and the log keeps a fixed number of items.
 * Uses the real Log.cpp with the stand-ins of scripts/launch-host. Run it
 * with scripts/quality/host-tests.py: AddressSanitizer finds an item that
 * reads a removed job.
 */

#include <Events.h>
#include <Job.h>
#include <Message.h>

#include "../distro/rest/src/servers/launch/Log.cpp"

#include <string>
#include <vector>


static int sFailures = 0;


static void
expect(bool condition, const char* what)
{
	if (condition)
		return;
	printf("FAIL: %s\n", what);
	sFailures++;
}


static std::vector<LogItem*>
items_of(Log& log)
{
	std::vector<LogItem*> items;
	LogItemList::Iterator iterator = log.Iterator();
	while (iterator.HasNext())
		items.push_back(iterator.Next());
	return items;
}


static void
delete_items(Log& log)
{
	// launch_daemon keeps its log until it ends
	std::vector<LogItem*> items = items_of(log);
	for (size_t i = 0; i < items.size(); i++)
		delete items[i];
}


static void
test_removed_job()
{
	struct {
		LogItemType	type;
		const char*	message;
		const char*	parameter;
		int32		value;
	} expected[] = {
		{kJobInitialized, "Job \"mail\" initialized.", NULL, 0},
		{kJobIgnored, NULL, "error", 5},
		{kJobSkipped, "Skipped job \"mail\"", NULL, 0},
		{kJobLaunched, NULL, "status", 0},
		{kJobTerminated, NULL, "status", 7},
		{kJobEnabled, "Job \"mail\" disabled", "enabled", 0},
		{kJobStopped, "Job \"mail\" force stopped", "force", 1},
		{kEvent, "Event triggered \"mail\": \"or [demand]\"", NULL, 0},
	};
	const size_t kCount = sizeof(expected) / sizeof(expected[0]);

	Log log;
	Job* job = new Job("mail");
	Event* event = new Event("or [demand]");
	log.JobInitialized(job);
	log.JobIgnored(job, 5);
	log.JobSkipped(job);
	log.JobLaunched(job, B_OK);
	log.JobTerminated(job, 7);
	log.JobEnabled(job, false);
	log.JobStopped(job, true);
	log.EventTriggered(job, event);
	delete job;
	delete event;

	std::vector<LogItem*> items = items_of(log);
	expect(items.size() == kCount, "one item for each call");
	for (size_t i = 0; i < items.size() && i < kCount; i++) {
		LogItem* item = items[i];
		expect(item->Type() == expected[i].type, "type");
		BString message = item->Message();
		expect(strstr(message.String(), "\"mail\"") != NULL,
			"the message names the job");
		if (expected[i].message != NULL)
			expect(message == expected[i].message, message.String());

		BMessage parameter;
		expect(item->GetParameter(parameter) == B_OK
			&& parameter.strings["job"] == "mail", "parameter: job");
		if (expected[i].parameter != NULL) {
			expect(parameter.numbers.count(expected[i].parameter) == 1
				&& parameter.numbers[expected[i].parameter]
					== expected[i].value, "parameter: value");
		}

		bool isEvent = item->Type() == kEvent;
		if (isEvent) {
			expect(parameter.strings["event"] == "or [demand]",
				"parameter: event");
		}
		expect(item->Matches("mail", NULL), "matches its job");
		expect(!item->Matches("media", NULL), "not another job");
		expect(!item->Matches(NULL, "network"), "not another event");
		if (!isEvent)
			expect(item->Matches(NULL, NULL), "matches without a filter");
		else {
			expect(item->Matches("mail", "demand"), "matches job and event");
			expect(!item->Matches("mail", "network"),
				"its job, another event");
		}
	}
	delete_items(log);
}


static void
test_full_log()
{
	Log log;
	const size_t kExtra = 25;
	for (size_t i = 0; i < kMaxItems + kExtra; i++) {
		char name[32];
		snprintf(name, sizeof(name), "event %zu", i);
		log.ExternalEventTriggered(name);
	}

	// LeakSanitizer reports the items that were dropped but not deleted.
	std::vector<LogItem*> items = items_of(log);
	expect(items.size() == kMaxItems, "the log keeps kMaxItems items");
	expect(items.front()->Matches(NULL, "event 25"), "the oldest ones go");
	expect(items.back()->Matches(NULL, "event 10024"), "the newest one stays");
	delete_items(log);
}


int
main()
{
	test_removed_job();
	test_full_log();
	if (sFailures != 0) {
		printf("%d checks failed\n", sFailures);
		return 1;
	}
	printf("launch_daemon log: all checks passed\n");
	return 0;
}
