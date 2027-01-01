/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

/*
 * Host test for who gets an answer from launch_daemon about a job
 * (issues #5895 and #5915): a request may only wait for a job that has been
 * launched or is going to be, and must wait for one that is. Uses the real Job.cpp with the stand-ins of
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
public:
	Event() : fTriggered(false) {}
	bool fTriggered;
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
::Event* BaseJob::Event() { return fEvent; }
void BaseJob::SetEvent(::Event* event) { fEvent = event; }
bool BaseJob::EventHasTriggered() const { return !fEvent || fEvent->fTriggered; }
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


class Jobs : public Finder {
public:
	virtual Job* FindJob(const char* name) const
	{
		std::map<std::string, Job*>::const_iterator found = fJobs.find(name);
		return found != fJobs.end() ? found->second : NULL;
	}
	virtual Target* FindTarget(const char*) const { return NULL; }

	std::map<std::string, Job*> fJobs;
};


static ConditionContext sContext;
static Jobs sJobs;


enum answer {
	kNotThere,
	kWaits,
	kTeam
};


static answer
ask(Job& job)
{
	BMessage::sReplies.clear();
	if (!job.WillBeLaunched(sJobs, sContext))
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
	mounted.fTriggered = true;
	expect(ask(job) == kWaits, "a job whose event came a moment ago");
	job.SetLaunching(true);
	expect(job.Run() == B_OK && answered(2, true),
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

	// the network or a file may be there when the event comes
	condition.fValue = false;
	expect(ask(job) == kWaits, "a condition that is not met yet");

	// as in LaunchDaemon::_LaunchJob() when the event comes
	event.fTriggered = true;
	job.CancelPendingLaunchData();
	expect(answered(2, false), "who waited hears that the job was skipped");
	expect(ask(job) == kNotThere, "a job that was skipped");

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


// The start launches a target by itself when its event comes.
static void
test_target_with_event()
{
	Event event;
	Condition condition(false);
	Target target("target");
	target.SetEvent(&event);
	target.SetCondition(&condition);
	Job job("job");
	job.SetTarget(&target);
	expect(ask(job) == kWaits, "a job of a target that waits for its event");
	// as in LaunchDaemon::_LaunchJobs()
	event.fTriggered = true;
	job.CancelPendingLaunchData();
	expect(answered(1, false), "who waited hears that the target was skipped");
	expect(ask(job) == kNotThere, "a job of a target that was skipped");
	condition.fValue = true;
	expect(ask(job) == kWaits, "a job of a target whose event just came");

	target.SetLaunched(true);
	job.SetLaunching(true);
	expect(job.Run() == B_OK && answered(1, true), "and answers");
}


static void
test_requirement()
{
	Event event;
	Job first("first");
	first.SetEvent(&event);
	Job second("second");
	second.AddRequirement("first");
	Job third("third");
	third.AddRequirement("second");
	sJobs.fJobs["first"] = &first;
	sJobs.fJobs["second"] = &second;
	sJobs.fJobs["third"] = &third;
	expect(ask(second) == kNotThere, "a job that nobody tried to start");

	// as in LaunchDaemon::_CanLaunchJobRequirements()
	first.AddPending("second");
	second.AddPending("third");
	expect(ask(second) == kWaits, "a job that waits for another one");
	second.CancelPendingLaunchData();
	expect(ask(third) == kWaits, "a job that waits for one that waits");
	third.CancelPendingLaunchData();

	first.SetLaunching(true);
	expect(first.Run() == B_OK, "the first one starts");
	expect(ask(second) == kWaits, "the other one is about to start");
	second.SetLaunching(true);
	expect(second.Run() == B_OK && answered(1, true), "and answers");

	// the first one ended before the last one could start
	second.TeamDeleted();
	expect(ask(third) == kNotThere, "a job that waits for one that has ended");
	sJobs.fJobs.clear();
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
	setvbuf(stdout, NULL, _IOLBF, 0);
	test_target_not_started();
	test_no_event();
	test_canceled();
	test_target_with_event();
	test_requirement();
	test_service();
	printf("%s\n", sFailures == 0 ? "PASS" : "FAIL");
	return sFailures == 0 ? 0 : 1;
}
