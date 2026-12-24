/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

/*
 * Host test for who gets an answer from launch_daemon about a job
 * (issues #5895 and #5915): a request may only wait for a job that has been
 * launched or is going to be. Uses the real Job.cpp with the stand-ins of
 * scripts/launch-job-host. ask() does what
 * LaunchDaemon::_HandleGetLaunchData() does with a job that is not a service.
 */

#include <Message.h>
#include <Roster.h>

#include "../distro/rest/src/servers/launch/Job.cpp"


std::vector<BMessage> BMessage::sReplies;
int32 BRoster::Private::sNextTeam = 100;
BRoster* be_roster = NULL;

static int sFailures = 0;


static void
expect(bool condition, const char* what)
{
	if (condition)
		return;
	printf("FAIL: %s\n", what);
	sFailures++;
}


// #pragma mark - what BaseJob.cpp, Target.cpp and the daemon do


class Condition {
public:
	Condition(bool value) : fValue(value) {}
	bool fValue;
};


class ConditionContext {
};


class Event {
};


BaseJob::BaseJob(const char* name) : BJob(name), fCondition(NULL), fEvent(NULL)
{
}


BaseJob::~BaseJob()
{
}


const char* BaseJob::Name() const { return Title().String(); }
void BaseJob::SetCondition(::Condition* condition) { fCondition = condition; }
const ::Event* BaseJob::Event() const { return fEvent; }
void BaseJob::SetEvent(::Event* event) { fEvent = event; }
const BStringList& BaseJob::Environment() const { return fEnvironment; }
BStringList& BaseJob::Environment() { return fEnvironment; }
void BaseJob::GetSourceFilesEnvironment(BStringList&) {}


bool
BaseJob::CheckCondition(ConditionContext&) const
{
	return fCondition == NULL || fCondition->fValue;
}


Target::Target(const char* name) : BaseJob(name), fLaunched(false)
{
}


void Target::SetLaunched(bool launched) { fLaunched = launched; }
status_t Target::Execute() { return B_OK; }
BString Utility::TranslatePath(const char* path) { return path; }


static ConditionContext sContext;


enum answer {
	kNotThere,
	kWaits,
	kTeam
};


static answer
ask(Job& job)
{
	BMessage::sReplies.clear();
	if (!job.WillBeLaunched(sContext))
		return kNotThere;

	BMessage* message = new BMessage;
	if (job.HandleGetLaunchData(message) != B_OK) {
		delete message;
		return kNotThere;
	}
	if (BMessage::sReplies.empty())
		return kWaits;
	return BMessage::sReplies[0].GetInt32("team", -1) >= 0 ? kTeam : kNotThere;
}


static bool
answered(size_t count, bool team)
{
	if (BMessage::sReplies.size() != count)
		return false;
	for (size_t i = 0; i < count; i++) {
		if ((BMessage::sReplies[i].GetInt32("team", -1) >= 0) != team)
			return false;
	}
	return true;
}


// #pragma mark - tests


// Sign in on the welcome screen: a job with an event, in a target that waits
// for Try R5.
static void
test_target_not_started()
{
	Target login("login");
	Event mounted;
	Job job("x-vnd.haiku-login");
	job.SetTarget(&login);
	job.SetEvent(&mounted);
	expect(ask(job) == kNotThere, "a job of a target that was not started");

	// Try R5, before the event
	login.SetLaunched(true);
	expect(ask(job) == kWaits, "a job that waits for its event");
	job.SetLaunching(true);
	expect(job.Run() == B_OK && answered(1, true),
		"who waited gets the team when it starts");
	expect(ask(job) == kTeam, "a job that runs");

	job.TeamDeleted();
	expect(ask(job) == kNotThere, "a job that has ended (#5895)");
	job.SetLaunching(true);
	expect(ask(job) == kWaits, "a job that is started again");
	expect(job.Run() == B_OK && answered(1, true), "and has started again");
}


static void
test_no_event()
{
	Target target("installer");
	target.SetLaunched(true);
	Job job("x-vnd.haiku-installer");
	job.SetTarget(&target);
	expect(ask(job) == kNotThere, "a job that nothing starts");
	job.SetLaunching(true);
	expect(ask(job) == kWaits, "a job in the queue");

	BRoster::Private::sNextTeam = B_ERROR;
	expect(job.Run() != B_OK && answered(1, false),
		"who waited hears that the start failed");
	BRoster::Private::sNextTeam = 100;
}


static void
test_canceled()
{
	Event event;
	Condition condition(true);
	Job job("job");
	job.SetEvent(&event);
	job.SetCondition(&condition);
	expect(ask(job) == kWaits, "a job without a target waits for its event");

	// as in LaunchDaemon::_LaunchJob() when the event comes
	condition.fValue = false;
	job.CancelPendingLaunchData();
	expect(answered(1, false), "who waited hears that the job was skipped");
	expect(ask(job) == kNotThere, "a job with a condition that is not met");

	condition.fValue = true;
	expect(ask(job) == kWaits, "a job with a condition that is met again");
	job.SetEnabled(false);
	expect(answered(1, false), "who waited hears that the job was turned off");
	expect(ask(job) == kNotThere, "a job that is turned off");

	job.SetEnabled(true);
	job.SetLaunching(true);
	expect(ask(job) == kWaits, "a job in the queue");
	job.SetEnabled(false);
	expect(answered(0, false), "a job in the queue still starts");
	expect(job.Run() == B_OK && answered(1, true), "and answers");
}


static void
test_service()
{
	Job job("service");
	job.SetService(true);
	expect(ask(job) == kWaits, "a service is started for who asks");
	expect(job.Run() == B_OK && answered(1, true), "and answers");
	job.TeamDeleted();
	expect(ask(job) == kWaits, "a service that ended is started again");
	job.CancelPendingLaunchData();
}


int
main()
{
	test_target_not_started();
	test_no_event();
	test_canceled();
	test_service();
	printf("%s\n", sFailures == 0 ? "PASS" : "FAIL");
	return sFailures == 0 ? 0 : 1;
}
