/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */


#include "StoreWindow.h"

#include <Application.h>
#include <AutoLocker.h>
#include <Button.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <ListItem.h>
#include <Message.h>
#include <Messenger.h>
#include <OutlineListView.h>
#include <ScrollView.h>
#include <StringView.h>
#include <SupportDefs.h>

#include <algorithm>
#include <map>
#include <vector>

#include "DepotInfo.h"
#include "Language.h"
#include "PackageClassificationInfo.h"
#include "PackageInfo.h"
#include "PackageLocalInfo.h"
#include "HaikuDepotConstants.h"
#include "LocaleUtils.h"
#include "Logger.h"
#include "PackageAction.h"
#include "PackageUtils.h"
#include "ProcessCoordinatorFactory.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "StoreWindow"


static const char* const kKeyErrorStatus = "errorStatus";

enum {
	MSG_COORDINATOR_CHANGED		= 'stcc',
	MSG_PACKAGES_CHANGED_STORE	= 'stpc',
	MSG_SELECTION_CHANGED		= 'stsl',
	MSG_INSTALL					= 'stin',
	MSG_REMOVE					= 'strm',
	MSG_REFRESH					= 'strf'
};


/*!	One app of one source. The package is the model's at the time the list
	was built; the list is built again when the model changes.
*/
class StoreAppItem : public BStringItem {
public:
	StoreAppItem(const PackageInfoRef& package, bool canInstall)
		:
		BStringItem(""),
		fPackage(package),
		fCanInstall(canInstall)
	{
		BString title;
		PackageUtils::TitleOrName(package, title);

		BString version;
		if (package->CoreInfo().IsSet() && package->CoreInfo()->Version().IsSet())
			version = package->CoreInfo()->Version()->ToString();

		BString text(title);
		if (!version.IsEmpty())
			text << "  " << version;

		PackageState state = PackageUtils::State(package);
		if (state == ACTIVATED || state == INSTALLED)
			text << "  (" << B_TRANSLATE("installed") << ")";
		else if (state == PENDING || state == DOWNLOADING)
			text << "  (" << B_TRANSLATE("working") << ")";
		else if (!canInstall)
			text << "  (" << B_TRANSLATE("listed only") << ")";

		SetText(text);
	}

	const PackageInfoRef& Package() const
	{
		return fPackage;
	}

	bool CanInstall() const
	{
		return fCanInstall;
	}

private:
	PackageInfoRef	fPackage;
	bool			fCanInstall;
};


class StorePackageListener : public PackageInfoListener {
public:
	StorePackageListener(StoreWindow* window)
		:
		fWindow(window)
	{
	}

	virtual void PackagesChanged(const PackageChangeEvents& events)
	{
		fWindow->PackagesChanged();
	}

private:
	StoreWindow*	fWindow;
};


StoreWindow::StoreWindow(bool firstRun)
	:
	BWindow(BRect(80, 80, 680, 580), B_TRANSLATE_SYSTEM_NAME("Appsolutely"),
		B_TITLED_WINDOW, B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS),
	fCoordinatorLock("coordinators"),
	fCoordinator(NULL),
	fQuitWhenIdle(false),
	fBulkLoadDone(false),
	fRebuildPending(0)
{
	_InitPreferredLanguage();

	fListView = new BOutlineListView("apps");
	fListView->SetSelectionMessage(new BMessage(MSG_SELECTION_CHANGED));
	fListView->SetInvocationMessage(new BMessage(MSG_INSTALL));
	BScrollView* scrollView = new BScrollView("apps scroll", fListView, 0, false, true);

	fInstallButton = new BButton("install", B_TRANSLATE("Install"),
		new BMessage(MSG_INSTALL));
	fRemoveButton = new BButton("remove", B_TRANSLATE("Remove"),
		new BMessage(MSG_REMOVE));
	fRefreshButton = new BButton("refresh", B_TRANSLATE("Refresh"),
		new BMessage(MSG_REFRESH));
	fStatusView = new BStringView("status", "");
	fStatusView->SetExplicitMinSize(BSize(200, B_SIZE_UNSET));
	fStatusView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(scrollView, 1.0f)
		.AddGroup(B_HORIZONTAL)
			.Add(fStatusView, 1.0f)
			.Add(fRefreshButton)
			.Add(fRemoveButton)
			.Add(fInstallButton)
		.End();

	fPackageListener = PackageInfoListenerRef(new StorePackageListener(this), true);
	fModel.AddPackageListener(fPackageListener);

	_UpdateButtons();
	_StartBulkLoad(firstRun);
}


StoreWindow::~StoreWindow()
{
}


bool
StoreWindow::QuitRequested()
{
	// The engine's processes hold the model; the window closes once they
	// have stopped.
	AutoLocker<BLocker> lock(&fCoordinatorLock);
	if (fCoordinator != NULL) {
		fQuitWhenIdle = true;
		_SetStatus(B_TRANSLATE("Stopping…"));
		_StopProcessCoordinators();
		return false;
	}

	be_app->PostMessage(MSG_MAIN_WINDOW_CLOSED);
	return true;
}


void
StoreWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case MSG_COORDINATOR_CHANGED:
			_HandleCoordinatorChanged(message);
			break;

		case MSG_BULK_LOAD_DONE:
		{
			int64 errorStatus = B_OK;
			message->FindInt64(kKeyErrorStatus, &errorStatus);
			fBulkLoadDone = true;
			fRefreshButton->SetEnabled(true);
			if (errorStatus != B_OK) {
				_SetStatus(B_TRANSLATE("Some app data could not be loaded. "
					"The list may be incomplete."));
			}
			_RebuildList();
			break;
		}

		case MSG_PACKAGE_ACTION_DONE:
			_RebuildList();
			break;

		case MSG_PACKAGES_CHANGED_STORE:
			atomic_set(&fRebuildPending, 0);
			if (fBulkLoadDone)
				_RebuildList();
			break;

		case MSG_SELECTION_CHANGED:
			_UpdateButtons();
			break;

		case MSG_INSTALL:
			_Install();
			break;

		case MSG_REMOVE:
			_Remove();
			break;

		case MSG_REFRESH:
			_StartBulkLoad(true);
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


/*!	Called by the model from any thread: one rebuild is asked at a time. */
void
StoreWindow::PackagesChanged()
{
	if (atomic_get_and_set(&fRebuildPending, 1) == 0)
		PostMessage(MSG_PACKAGES_CHANGED_STORE);
}


void
StoreWindow::CoordinatorChanged(ProcessCoordinatorState& coordinatorState)
{
	BMessage message(MSG_COORDINATOR_CHANGED);
	if (coordinatorState.Archive(&message, true) != B_OK) {
		HDERROR("unable to archive the state of a process coordinator");
		return;
	}
	BMessenger(this).SendMessage(&message);
}


void
StoreWindow::_InitPreferredLanguage()
{
	const std::vector<LanguageRef> existingLanguages = fModel.Languages();
	LanguageRef defaultLanguage = LocaleUtils::DeriveDefaultLanguage(existingLanguages);
	std::vector<LanguageRef> languages(existingLanguages.begin(), existingLanguages.end());

	if (std::find(languages.begin(), languages.end(), defaultLanguage) == languages.end())
		languages.push_back(defaultLanguage);

	fModel.SetLanguagesAndPreferred(languages, defaultLanguage);
}


void
StoreWindow::_StartBulkLoad(bool force)
{
	fBulkLoadDone = false;
	fRefreshButton->SetEnabled(false);
	_SetStatus(B_TRANSLATE("Loading apps…"));
	_AddProcessCoordinator(ProcessCoordinatorFactory::CreateBulkLoadCoordinator(&fModel, force));
}


void
StoreWindow::_AddProcessCoordinator(ProcessCoordinator* coordinator)
{
	AutoLocker<BLocker> lock(&fCoordinatorLock);

	if (fQuitWhenIdle) {
		delete coordinator;
		return;
	}

	coordinator->SetListener(this);

	if (fCoordinator == NULL) {
		fCoordinator = coordinator;
		fCoordinator->Start();
	} else
		fCoordinatorQueue.push(coordinator);

	_UpdateButtons();
}


void
StoreWindow::_HandleCoordinatorChanged(BMessage* message)
{
	ProcessCoordinatorState state(message);

	if (_FinishCoordinator(state)) {
		be_app->PostMessage(MSG_MAIN_WINDOW_CLOSED);
		Quit();
		return;
	}

	_UpdateButtons();
}


/*!	Takes in a change of the running coordinator; starts the next one when
	it has finished. Returns true when the window should close now.
*/
bool
StoreWindow::_FinishCoordinator(ProcessCoordinatorState& state)
{
	AutoLocker<BLocker> lock(&fCoordinatorLock);

	if (fCoordinator == NULL
		|| fCoordinator->Identifier() != state.ProcessCoordinatorIdentifier()) {
		return false;
	}

	if (state.IsRunning()) {
		_SetStatus(state.Message());
		return false;
	}

	BMessage* doneMessage = fCoordinator->Message();
	if (doneMessage != NULL) {
		BMessage copy(*doneMessage);
		copy.AddInt64(kKeyErrorStatus, static_cast<int64>(fCoordinator->ErrorStatus()));
		PostMessage(&copy);
	}

	delete fCoordinator;
	fCoordinator = NULL;

	if (!fCoordinatorQueue.empty()) {
		fCoordinator = fCoordinatorQueue.front();
		fCoordinatorQueue.pop();
		fCoordinator->Start();
		return false;
	}

	_SetStatus("");
	return fQuitWhenIdle;
}


void
StoreWindow::_StopProcessCoordinators()
{
	while (!fCoordinatorQueue.empty()) {
		delete fCoordinatorQueue.front();
		fCoordinatorQueue.pop();
	}

	if (fCoordinator != NULL)
		fCoordinator->RequestStop();
}


/*!	The sources in the store's order: the lower priority number first (R5's
	source, then HaikuPorts), then by name (S3, P1).
*/
static bool
depot_before(const DepotInfoRef& a, const DepotInfoRef& b)
{
	if (a->Priority() != b->Priority()) {
		// 0 is "not set" and goes after every set priority.
		if (a->Priority() == 0)
			return false;
		if (b->Priority() == 0)
			return true;
		return a->Priority() < b->Priority();
	}
	return a->Name().ICompare(b->Name()) < 0;
}


static bool
package_before(const PackageInfoRef& a, const PackageInfoRef& b)
{
	BString titleA;
	BString titleB;
	PackageUtils::TitleOrName(a, titleA);
	PackageUtils::TitleOrName(b, titleB);
	return titleA.ICompare(titleB) < 0;
}


void
StoreWindow::_RebuildList()
{
	BString selectedName;
	BString selectedDepot;
	StoreAppItem* selected = _SelectedApp();
	if (selected != NULL) {
		selectedName = selected->Package()->Name();
		selectedDepot = PackageUtils::DepotName(selected->Package());
	}

	for (int32 i = fListView->FullListCountItems() - 1; i >= 0; i--)
		delete fListView->FullListItemAt(i);
	fListView->MakeEmpty();

	std::vector<DepotInfoRef> depots = fModel.Depots();
	std::sort(depots.begin(), depots.end(), depot_before);

	std::map<BString, std::vector<PackageInfoRef> > packagesByDepot;
	std::vector<PackageInfoRef> packages = fModel.AllPackages();
	std::vector<PackageInfoRef>::const_iterator itPackage;
	for (itPackage = packages.begin(); itPackage != packages.end(); itPackage++) {
		// Only apps that a person starts (desktop apps) are listed, as
		// HaikuDepot's default filter does; libraries and tools come in with
		// them.
		PackageClassificationInfoRef classification
			= (*itPackage)->PackageClassificationInfo();
		if (!classification.IsSet() || !classification->IsDesktop())
			continue;
		packagesByDepot[PackageUtils::DepotName(*itPackage)].push_back(*itPackage);
	}

	StoreAppItem* toSelect = NULL;

	std::vector<DepotInfoRef>::const_iterator itDepot;
	for (itDepot = depots.begin(); itDepot != depots.end(); itDepot++) {
		std::vector<PackageInfoRef>& depotPackages = packagesByDepot[(*itDepot)->Name()];
		if (depotPackages.empty())
			continue;

		std::sort(depotPackages.begin(), depotPackages.end(), package_before);

		BString sourceText((*itDepot)->Name());
		if ((*itDepot)->IsListedWithoutRepository())
			sourceText << "  (" << B_TRANSLATE("cannot install yet") << ")";
		BStringItem* sourceItem = new BStringItem(sourceText);
		fListView->AddItem(sourceItem);

		bool canInstall = !(*itDepot)->IsListedWithoutRepository();
		std::vector<PackageInfoRef>::const_iterator it;
		for (it = depotPackages.begin(); it != depotPackages.end(); it++) {
			StoreAppItem* item = new StoreAppItem(*it, canInstall);
			fListView->AddUnder(item, sourceItem);
			if ((*it)->Name() == selectedName && (*itDepot)->Name() == selectedDepot)
				toSelect = item;
		}
	}

	if (toSelect != NULL) {
		int32 index = fListView->IndexOf(toSelect);
		if (index >= 0)
			fListView->Select(index);
	}

	_UpdateButtons();
}


StoreAppItem*
StoreWindow::_SelectedApp() const
{
	int32 index = fListView->CurrentSelection();
	if (index < 0)
		return NULL;
	return dynamic_cast<StoreAppItem*>(fListView->ItemAt(index));
}


void
StoreWindow::_UpdateButtons()
{
	bool busy;
	{
		AutoLocker<BLocker> lock(&fCoordinatorLock);
		busy = fCoordinator != NULL;
	}

	StoreAppItem* item = _SelectedApp();
	PackageState state = NONE;
	bool systemPackage = false;
	if (item != NULL) {
		state = PackageUtils::State(item->Package());
		PackageLocalInfoRef localInfo = item->Package()->LocalInfo();
		systemPackage = localInfo.IsSet()
			&& (localInfo->IsSystemPackage() || localInfo->IsSystemDependency());
	}

	fInstallButton->SetEnabled(!busy && item != NULL && item->CanInstall()
		&& (state == NONE || state == UNINSTALLED));
	fRemoveButton->SetEnabled(!busy && item != NULL && !systemPackage
		&& (state == ACTIVATED || state == INSTALLED));
}


void
StoreWindow::_Install()
{
	StoreAppItem* item = _SelectedApp();
	if (item == NULL || !fInstallButton->IsEnabled())
		return;

	const PackageInfoRef& package = item->Package();
	BString title;
	PackageUtils::TitleOrName(package, title);

	InstallPackageAction action(package->Name(), title, PackageUtils::DepotName(package));
	_AddProcessCoordinator(
		ProcessCoordinatorFactory::CreateInstallPackageActionCoordinator(&fModel, action));
}


void
StoreWindow::_Remove()
{
	StoreAppItem* item = _SelectedApp();
	if (item == NULL || !fRemoveButton->IsEnabled())
		return;

	const PackageInfoRef& package = item->Package();
	BString title;
	PackageUtils::TitleOrName(package, title);

	UninstallPackageAction action(package->Name(), title);
	_AddProcessCoordinator(
		ProcessCoordinatorFactory::CreateUninstallPackageActionCoordinator(&fModel, action));
}


void
StoreWindow::_SetStatus(const BString& text)
{
	fStatusView->SetText(text.String());
}
