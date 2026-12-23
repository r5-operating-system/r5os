/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */


#include "ReviewServer.h"

#include <new>
#include <stdio.h>

#include <OS.h>
#include <Url.h>

#include <AutoDeleter.h>
#include <HttpHeaders.h>
#include <HttpRequest.h>
#include <Json.h>
#include <UrlContext.h>
#include <UrlProtocolListener.h>
#include <UrlProtocolRoster.h>

#include "HaikuDepotConstants.h"
#include "Logger.h"
#include "ReviewAccount.h"
#include "ServerHelper.h"
#include "ServerSettings.h"
#include "WebAppInterface.h"


using namespace BPrivate::Network;


static const bigtime_t kTimeout = 20 * 1000000LL;
static const size_t kMaxAnswer = 4 * 1024 * 1024;

int32 ReviewServer::sRunning = 0;


/*!	Refuses a certificate that does not check out, as the base class does,
	and drops the debug messages, which hold the session.
*/
class QuietListener : public BUrlProtocolListener {
public:
	virtual bool CertificateVerificationFailed(BUrlRequest* caller, BCertificate& certificate,
		const char* message)
	{
		HDERROR("review server: the certificate is refused: %s", message);
		return false;
	}

	virtual void DebugMessage(BUrlRequest* caller, BUrlProtocolDebugMessage type,
		const char* text)
	{
	}
};


/*!	The answer in memory, up to a limit. */
class AnswerIO : public BMallocIO {
public:
	virtual ssize_t WriteAt(off_t position, const void* buffer, size_t size)
	{
		if (position < 0 || size > kMaxAnswer
			|| position > static_cast<off_t>(kMaxAnswer - size)) {
			return B_BUFFER_OVERFLOW;
		}
		return BMallocIO::WriteAt(position, buffer, size);
	}
};


struct RunningCall {
	ReviewCall	call;
	BMessenger	target;
	BMessage	answer;
};


/*!	Text as a JSON string. BJsonTextWriter is not used for what a person
	writes: it has room for four hex digits only, so an emoji came out as
	another character and wrote one byte past its buffer. JSON takes UTF-8
	as it is; only these have to be escaped.
*/
static void
append_json_string(BString& json, const char* text)
{
	json << '"';
	for (const char* c = text; *c != '\0'; c++) {
		if (*c == '"' || *c == '\\')
			json << '\\' << *c;
		else if (static_cast<uint8>(*c) < ' ') {
			char escaped[8];
			snprintf(escaped, sizeof(escaped), "\\u%04x", static_cast<unsigned int>(*c));
			json << escaped;
		} else
			json << *c;
	}
	json << '"';
}


static BString
json_object(const BMessage& fields)
{
	BString json("{");
	char* name;
	type_code type;
	int32 count;
	for (int32 i = 0; fields.GetInfo(B_ANY_TYPE, i, &name, &type, &count) == B_OK; i++) {
		if (i > 0)
			json << ',';
		append_json_string(json, name);
		json << ':';
		switch (type) {
			case B_BOOL_TYPE:
				json << (fields.GetBool(name, false) ? "true" : "false");
				break;
			case B_INT32_TYPE:
				json << fields.GetInt32(name, 0);
				break;
			default:
				if (count > 1)
					json << '[';
				for (int32 j = 0; j < count; j++) {
					if (j > 0)
						json << ',';
					append_json_string(json, fields.GetString(name, j, ""));
				}
				if (count > 1)
					json << ']';
				break;
		}
	}
	return json << '}';
}


// #pragma mark - ReviewCall


ReviewCall::ReviewCall(const char* path)
	:
	path(path),
	signedIn(false),
	wantBody(false)
{
}


// #pragma mark - ReviewServer


/*static*/ status_t
ReviewServer::Call(const ReviewCall& call, BMessage& envelope, BString* body)
{
	BString token(call.token);
	if (call.signedIn) {
		ReviewAccount::Load();
		token = ReviewAccount::Token();
		if (token.IsEmpty()) {
			// the answer the server would give, without asking it
			BMessage error;
			error.AddDouble("code", ERROR_CODE_AUTHORIZATIONFAILURE);
			return envelope.AddMessage("error", &error);
		}
	}

	BString text;
	status_t status = _Send(call, token, text);
	if (status != B_OK) {
		HDERROR("review server: [%s] failed: %s", call.path.String(), strerror(status));
		return status;
	}

	if (body != NULL)
		*body = text;
	if (!call.document.IsEmpty())
		return B_OK;

	status = BPrivate::BJson::Parse(text, envelope);
	if (status != B_OK) {
		HDERROR("review server: the answer to [%s] is not JSON", call.path.String());
		return status;
	}
	if (!envelope.HasMessage("result") && !envelope.HasMessage("error"))
		return B_BAD_DATA;

	// the session has ended: on the server too, or it was ended there
	if (call.signedIn && WebAppInterface::ErrorCodeFromResponse(envelope)
			== ERROR_CODE_AUTHORIZATIONFAILURE) {
		ReviewAccount::Forget(token);
	}
	return B_OK;
}


/*static*/ status_t
ReviewServer::Start(const ReviewCall& call, const BMessenger& target, const BMessage& answer)
{
	RunningCall* running = new(std::nothrow) RunningCall;
	if (running == NULL)
		return B_NO_MEMORY;
	running->call = call;
	running->target = target;
	running->answer = answer;

	atomic_add(&sRunning, 1);
	thread_id thread = spawn_thread(&_Thread, "review server call", B_NORMAL_PRIORITY, running);
	status_t status = thread < 0 ? thread : resume_thread(thread);
	if (status != B_OK) {
		if (thread >= 0)
			kill_thread(thread);
		delete running;
		atomic_add(&sRunning, -1);

		// the caller waits for an answer in any case
		BMessage failed(answer);
		_AddAnswer(failed, status, BMessage());
		target.SendMessage(&failed);
	}
	return status;
}


/*static*/ void
ReviewServer::WaitForCalls(bigtime_t timeout)
{
	bigtime_t end = system_time() + timeout;
	while (atomic_get(&sRunning) > 0 && system_time() < end)
		snooze(20000);
}


/*static*/ status_t
ReviewServer::_Thread(void* data)
{
	RunningCall* running = static_cast<RunningCall*>(data);
	BMessage envelope;
	BString body;
	status_t status = Call(running->call, envelope, &body);
	_AddAnswer(running->answer, status, envelope);
	if (running->call.wantBody || !running->call.document.IsEmpty())
		running->answer.AddString("body", body);
	running->target.SendMessage(&running->answer);
	delete running;
	atomic_add(&sRunning, -1);
	return B_OK;
}


/*static*/ void
ReviewServer::_AddAnswer(BMessage& answer, status_t status, const BMessage& envelope)
{
	answer.AddInt32("status", status);
	BMessage error;
	int32 code = 0;
	if (envelope.FindMessage("error", &error) == B_OK) {
		code = static_cast<int32>(error.GetDouble("code", B_ERROR));
		BMessage data;
		BMessage first;
		if (error.FindMessage("data", &data) == B_OK && data.FindMessage("0", &first) == B_OK) {
			answer.AddString("field", first.GetString("key", ""));
			answer.AddString("why", first.GetString("value", ""));
		}
	}
	answer.AddInt32("code", code);
	BMessage result;
	if (envelope.FindMessage("result", &result) == B_OK)
		answer.AddMessage("result", &result);
}


/*static*/ status_t
ReviewServer::_Send(const ReviewCall& call, const BString& token, BString& body)
{
	BString address = ServerSettings::ReviewServerUrl();
	if (address.IsEmpty())
		return B_UNSUPPORTED;
	if (!ServerHelper::IsNetworkAvailable())
		return HD_NETWORK_INACCESSIBLE;

	bool fetchesDocument = !call.document.IsEmpty();
	if (fetchesDocument)
		address << "/__user/usageconditions/" << call.document << "/document.md";
	else
		address << "/__api/v2/" << call.path;
	BUrl url(address.String(), true);

	QuietListener listener;
	AnswerIO answer;
	// a context of its own, so no cookies and no accepted certificates
	BReference<BUrlContext> context(new BUrlContext(), true);
	ObjectDeleter<BUrlRequest> request(
		BUrlProtocolRoster::MakeRequest(url, &answer, &listener, context));
	BHttpRequest* http = dynamic_cast<BHttpRequest*>(request.Get());
	if (http == NULL)
		return B_NOT_SUPPORTED;

	BHttpHeaders headers;
	ServerSettings::AugmentHeaders(headers);
	if (!token.IsEmpty())
		headers.AddHeader("Authorization", BString("Bearer ") << token);
	if (!fetchesDocument) {
		headers.AddHeader("Content-Type", "application/json");
		headers.AddHeader("Accept", "application/json");
		BString json = json_object(call.request);
		BMallocIO* input = new BMallocIO();
		http->AdoptInputData(input, json.Length());
			// deletes it
		status_t status = input->WriteExactly(json.String(), json.Length());
		if (status != B_OK)
			return status;
	}
	http->SetMethod(fetchesDocument ? B_HTTP_GET : B_HTTP_POST);
	http->SetHeaders(headers);
	http->SetFollowLocation(false);
		// a redirect could lead elsewhere, also to http
	http->SetTimeout(kTimeout);

	thread_id thread = http->Run();
	if (thread < 0)
		return thread;
	wait_for_thread(thread, NULL);

	if (http->Status() != B_OK)
		return http->Status();
	int32 statusCode = dynamic_cast<const BHttpResult&>(http->Result()).StatusCode();
	if (statusCode != B_HTTP_STATUS_OK) {
		HDERROR("review server: [%s] answered with http status %" B_PRId32, call.path.String(),
			statusCode);
		return B_IO_ERROR;
	}

	body.SetTo(static_cast<const char*>(answer.Buffer()), answer.BufferLength());
	return B_OK;
}
