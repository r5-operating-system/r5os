/*
 * Copyright 2017-2026, Andrew Lindesay <apl@lindesay.co.nz>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */


#include "ServerHelper.h"

#include <Catalog.h>
#include <NetworkInterface.h>
#include <NetworkRoster.h>

#include "Logger.h"
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include "AppUtils.h"
// SPDX-SnippetEnd
#include "HaikuDepotConstants.h"
#include "ServerSettings.h"
#include "WebAppInterface.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "ServerHelper"

static const char* const kKeyMinimumVersion = "minimum_version";

/*! This is an HTTP header that the sever will send back to the client to inform
	it about a version limit.
*/
static const char* const kKeyHeaderMinimumVersion = "X-Desktop-Application-Minimum-Version";


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	\brief Reports a JSON-RPC error that the application server sent to the
	face, which shows it to the person (ServerJsonRpcErrorAlert()).
	\param responsePayload The top level payload returned from the server.
*/

/*static*/ void
ServerHelper::NotifyServerJsonRpcError(BMessage& responsePayload)
{
	BMessage message(MSG_SERVER_ERROR);
	message.AddMessage("error", &responsePayload);
	AppUtils::PostReport(&message);
}


/*static*/ SimpleAlert
ServerHelper::ServerJsonRpcErrorAlert(BMessage* responseEnvelopeMessage)
{
	BMessage errorMessage;
	int32 errorCode = 0;

	if (responseEnvelopeMessage->FindMessage("error", &errorMessage) == B_OK)
		errorCode = WebAppInterface::ErrorCodeFromResponse(errorMessage);

	BString alertText;

	switch (errorCode) {
		case ERROR_CODE_VALIDATION:
			alertText = B_TRANSLATE("A validation error has occurred");
			break;
		case ERROR_CODE_OBJECTNOTFOUND:
			alertText = B_TRANSLATE("A requested object or an object involved"
				" in the request was not found on the server.");
			break;
		case ERROR_CODE_CAPTCHABADRESPONSE:
			alertText = B_TRANSLATE("The response to the captcha was"
				" incorrect.");
			break;
		case ERROR_CODE_AUTHORIZATIONFAILURE:
		case ERROR_CODE_AUTHORIZATIONRULECONFLICT:
			alertText = B_TRANSLATE("Authorization or security issue. Logout"
				" and log back in again to check that your password is correct"
				" and also check that you have agreed to the latest usage"
				" conditions.");
			break;
		default:
			alertText.SetToFormat(
				B_TRANSLATE("An unexpected error has been sent from the"
					" server [%" B_PRIi32 "]"), errorCode);
			break;
	}

	return SimpleAlert(B_TRANSLATE("Server error"), alertText, B_STOP_ALERT);
}


/*static*/ void
ServerHelper::NotifyTransportError(status_t error)
{
	switch (error) {
		case HD_CLIENT_TOO_OLD:
				// this is handled earlier on because it requires some
				// information from the HTTP request to create a sensible
				// error message.
			break;

		default:
		{
			if (ServerSettings::ForceNoNetwork()) {
				HDERROR("Even though the user has opted to force no networking, a"
					" network transport error has arisen.");
				break;
			}
			BMessage message(MSG_NETWORK_TRANSPORT_ERROR);
			message.AddInt64("errno", (int64) error);
			AppUtils::PostReport(&message);
			break;
		}
	}
}


/*! The text for a transport error. The face shows it with two buttons,
	"Stop network use" and "OK"; the first calls
	ServerSettings::SetForceNoNetwork(true).
*/

/*static*/ SimpleAlert
ServerHelper::TransportErrorAlert(BMessage* message)
{
	int64 errnoInt64 = B_ERROR;
	message->FindInt64("errno", &errnoInt64);
	status_t error = (status_t) errnoInt64;

	BString errorDescription("?");
	BString alertText;

	switch (error) {
		case HD_NETWORK_INACCESSIBLE:
			errorDescription = B_TRANSLATE("Network error");
			break;
		default:
			errorDescription.SetTo(strerror(error));
			break;
	}

	alertText.SetToFormat(B_TRANSLATE("A network transport error has arisen communicating with the"
									  " server system: %s"),
		errorDescription.String());

	return SimpleAlert(B_TRANSLATE("Network transport error"), alertText, B_WARNING_ALERT);
}


/*static*/ void
ServerHelper::NotifyClientTooOld(const BHttpHeaders& responseHeaders)
{
	if (!ServerSettings::IsClientTooOld()) {
		ServerSettings::SetClientTooOld();

		const char* minimumVersionC = responseHeaders[kKeyHeaderMinimumVersion];
		BMessage message(MSG_CLIENT_TOO_OLD);

		if (minimumVersionC != NULL && strlen(minimumVersionC) != 0) {
			message.AddString(kKeyMinimumVersion, minimumVersionC);
		}

		AppUtils::PostReport(&message);
	}
}


/*static*/ SimpleAlert
ServerHelper::ClientTooOldAlert(BMessage* message)
{
	BString minimumVersion;
	BString alertText;

	if (message->FindString(kKeyMinimumVersion, &minimumVersion) != B_OK)
		minimumVersion = "???";

	alertText.SetToFormat(
		B_TRANSLATE("This application is too old to communicate with the"
			" server system. Obtain a newer version of this application"
			" by updating your system. The minimum required version of this"
			" application is \"%s\"."), minimumVersion.String());

	return SimpleAlert(B_TRANSLATE("Client version too old"), alertText, B_WARNING_ALERT);
}
// SPDX-SnippetEnd


/*static*/ bool
ServerHelper::IsNetworkAvailable()
{
	return !ServerSettings::ForceNoNetwork() && IsPlatformNetworkAvailable();
}


/*static*/ bool
ServerHelper::IsPlatformNetworkAvailable()
{
	BNetworkRoster& roster = BNetworkRoster::Default();
	BNetworkInterface interface;
	uint32 cookie = 0;
	while (roster.GetNextInterface(&cookie, interface) == B_OK) {
		uint32 flags = interface.Flags();
		if ((flags & IFF_LOOPBACK) == 0
			&& (flags & (IFF_UP | IFF_LINK)) == (IFF_UP | IFF_LINK)) {
			return true;
		}
	}

	return false;
}


/*! If the response is an error and the error is a validation failure then
 * various validation errors may be carried in the error data.  These are
 * copied into the supplied failures.  An abridged example input JSON structure
 * would be;
 *
 * \code
 * {
 *   ...
 *   "error": {
 *     "code": -32800,
 *     "data": { "nickname": "required" }
       },
       ...
 *   }
 * }
 * \endcode
 *
 * \param failures is the object into which the validation failures are to be
 *   written.
 * \param responseEnvelopeMessage is a representation of the entire
 *   response sent back from the server when the error occurred.
 *
 */

/*static*/ void
ServerHelper::GetFailuresFromJsonRpcError(
	ValidationFailures& failures, BMessage& responseEnvelopeMessage)
{
	BMessage errorMessage;

	if (responseEnvelopeMessage.FindMessage("error", &errorMessage) == B_OK) {
		BMessage dataMessage;

		if (errorMessage.FindMessage("data", &dataMessage) == B_OK) {

			// the names and values (strings) are key-value pairs indicating
			// the error.

			int32 i = 0;
			BMessage dataItemMessage;

			while (dataMessage.FindMessage(BString() << i, &dataItemMessage)
					== B_OK) {
				BString key;
				BString value;
				if (dataItemMessage.FindString("key", &key) == B_OK
					&& dataItemMessage.FindString("value", &value) == B_OK) {
					failures.AddFailure(key, value);
				} else {
					HDERROR("possibly corrupt validation message missing key "
						"or value");
				}
				i++;
			}
		}
	}
}
