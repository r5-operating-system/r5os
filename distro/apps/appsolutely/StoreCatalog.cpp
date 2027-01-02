/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */


#include "StoreCatalog.h"

#include "StoreViews.h"

#include <ActionCard.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <Font.h>
#include <Node.h>
#include <Path.h>
#include <StringFormat.h>
#include <StringForSize.h>

#include <package/PackageInfo.h>
#include <package/PackageInfoSet.h>
#include <package/PackageRoster.h>
#include <package/PackageSource.h>

#include <sys/stat.h>

#include <algorithm>
#include <memory>
#include <set>

#include "BitmapHolder.h"
#include "DepotInfo.h"
#include "HaikuDepotConstants.h"
#include "LocaleUtils.h"
#include "PackageClassificationInfo.h"
#include "PackageCoreInfo.h"
#include "PackageIconRepository.h"
#include "PackageKitUtils.h"
#include "PackageLocalInfo.h"
#include "PackageLocalizedText.h"
#include "PackageScreenshotInfo.h"
#include "PackageUtils.h"
#include "ScreenshotInfo.h"
#include "ServerSettings.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "StoreCatalog"


using namespace BPackageKit;


StoreApp::StoreApp()
	:
	madeForR5(false),
	canInstall(false),
	desktop(false),
	installed(false),
	canOpen(false),
	installedSize(0),
	installedTime(0),
	alsoFromR5(false)
{
}


struct InstalledPackage {
	BPackageVersion	version;
	off_t			size;
	bigtime_t		time;
	BString			path;
	BString			source;
	BString			sourceId;
};


/*!	The packages active in the system location (R5 has no home location,
	docs/MULTIUSER.md), with the size and time of their files.
*/
static void
installed_packages(std::map<BString, InstalledPackage>& installed)
{
	BPackageRoster roster;
	BPackageInfoSet infos;
	if (roster.GetActivePackages(B_PACKAGE_INSTALLATION_LOCATION_SYSTEM, infos) != B_OK)
		return;

	BPath packagesPath;
	bool havePath = find_directory(B_SYSTEM_PACKAGES_DIRECTORY, &packagesPath) == B_OK;
	BPackageKit::BPrivate::PackageSource sources;

	BPackageInfoSet::Iterator it = infos.GetIterator();
	while (const BPackageInfo* info = it.Next()) {
		InstalledPackage package;
		package.version = info->Version();
		package.size = 0;
		package.time = 0;
		if (havePath) {
			BPath path(packagesPath);
			path.Append(info->CanonicalFileName());
			package.path = path.Path();
			sources.Get(path.Path(), package.source, package.sourceId);
			BEntry entry(path.Path());
			struct stat st;
			if (entry.GetStat(&st) == B_OK) {
				package.size = st.st_size;
				package.time = st.st_mtime;
			}
		}
		installed[info->Name()] = package;
	}
}


/*!	The names of the packages with a program in Deskbar's menu, the same links
	OpenPackageProcess looks for. The package file system says of each link
	which package it is from, so no package file has to be read.
*/
static void
packages_to_open(const BPath& folder, std::set<BString>& names)
{
	BDirectory directory(folder.Path());
	BEntry entry;
	while (directory.GetNextEntry(&entry) == B_OK) {
		BPath path;
		if (entry.GetPath(&path) != B_OK)
			continue;
		if (entry.IsDirectory()) {
			packages_to_open(path, names);
			continue;
		}
		BNode node(&entry);
		BString package;
		if (!entry.IsSymLink()
			|| node.ReadAttrString("SYS:PACKAGE", &package) != B_OK)
			continue;
		// "name-version"; a name has no "-"
		const int32 end = package.FindFirst('-');
		if (end > 0)
			package.Truncate(end);
		names.insert(package);
	}
}


/*!	The names of every installed package with something to open. */
static void
packages_to_open(std::set<BString>& names)
{
	BPath menu;
	if (find_directory(B_SYSTEM_DATA_DIRECTORY, &menu) == B_OK
		&& menu.Append("deskbar/menu") == B_OK) {
		packages_to_open(menu, names);
	}
}


static bool
app_before(const StoreApp& a, const StoreApp& b)
{
	int compare = a.title.ICompare(b.title);
	if (compare != 0)
		return compare < 0;
	return a.name < b.name;
}


// the screenshots kept decoded: about 1.2 MB each at 12 points
static const size_t kPictureLimit = 64;


StoreCatalog::StoreCatalog()
	:
	fUpdates(0),
	fAlsoFromR5(0),
	fPictureUse(0)
{
}


void
StoreCatalog::Rebuild(Model& model)
{
	fApps.clear();
	fIndex.clear();
	fUpdates = 0;
	fAlsoFromR5 = 0;

	std::map<BString, InstalledPackage> installed;
	installed_packages(installed);
	std::set<BString> toOpen;
	packages_to_open(toOpen);

	// Packages() gives the store's pick of every name: the package of the
	// source with the best priority, R5's first (P1, S3).
	const std::vector<PackageInfoRef> packages = model.Packages();
	std::vector<PackageInfoRef>::const_iterator it;
	for (it = packages.begin(); it != packages.end(); it++) {
		const PackageInfoRef& package = *it;
		StoreApp app;
		app.package = package;
		app.name = package->Name();
		PackageUtils::TitleOrName(package, app.title);
		PackageUtils::Summary(package, app.summary);
		app.depot = PackageUtils::DepotName(package);

		// a package of no source that was removed is no app any more: the
		// model keeps it until the next refresh
		std::map<BString, InstalledPackage>::const_iterator found
			= installed.find(app.name);
		DepotInfoRef depot = model.DepotForName(app.depot);
		if (found == installed.end() && depot.IsSet()
			&& depot->Identifier() == LOCAL_DEPOT_IDENTIFIER) {
			continue;
		}

		app.madeForR5 = IsR5Depot(model, app.depot);
		app.canInstall = CanInstallFrom(model, app.depot);

		PackageClassificationInfoRef classification = package->PackageClassificationInfo();
		app.desktop = classification.IsSet() && classification->IsDesktop();

		if (found != installed.end()) {
			app.installed = true;
			app.canOpen = toOpen.find(app.name) != toOpen.end();
			app.installedVersion = found->second.version;
			app.installedSize = found->second.size;
			app.installedTime = found->second.time;
			app.installedPath = found->second.path;
			app.installedDepot = found->second.source;
			app.installedSourceId = found->second.sourceId;
			bool sourceKnown = !app.installedSourceId.IsEmpty();

			std::vector<PackageInfoRef> versions = Versions(model, app.name);
			// Only a source that can install is offered as an update or a
			// switch: R5's is listed before its repository exists.
			PackageInfoRef r5Package;
			PackageInfoRef otherPackage;
			bool fromR5 = false;
			std::vector<PackageInfoRef>::const_iterator itVersion;
			for (itVersion = versions.begin(); itVersion != versions.end(); itVersion++) {
				PackageVersionRef version = PackageUtils::Version(*itVersion);
				BString versionDepot = PackageUtils::DepotName(*itVersion);
				bool isR5 = IsR5Depot(model, versionDepot);
				DepotInfoRef source = model.DepotForName(versionDepot);
				bool own = sourceKnown && source.IsSet()
					&& source->Identifier() == app.installedSourceId;
				// While the source is not known, R5's own version says it
				// is R5's; anything else counts as another source.
				if (isR5 && (own || (!sourceKnown && version.IsSet()
						&& version->Compare(app.installedVersion) == 0))) {
					fromR5 = true;
				}
				if (!CanInstallFrom(model, versionDepot))
					continue;
				if (isR5) {
					if (!r5Package.IsSet())
						r5Package = *itVersion;
				} else if (!otherPackage.IsSet() && (own || !sourceKnown))
					otherPackage = *itVersion;
			}

			// An update comes from the app's own source. R5 having it too is
			// only offered (P3): nothing moves without a yes.
			PackageInfoRef next = fromR5 ? r5Package : otherPackage;
			PackageVersionRef nextVersion = PackageUtils::Version(next);
			if (nextVersion.IsSet() && *nextVersion > app.installedVersion)
				app.update = next;
			app.alsoFromR5 = !fromR5 && r5Package.IsSet();

			if (app.update.IsSet())
				fUpdates++;
			if (app.alsoFromR5)
				fAlsoFromR5++;
		}

		fApps.push_back(app);
	}

	std::sort(fApps.begin(), fApps.end(), app_before);
	for (size_t i = 0; i < fApps.size(); i++)
		fIndex[fApps[i].name] = i;

	_UpdateFiles();
}


status_t
StoreCatalog::AddFile(const BString& path)
{
	BPackageInfo info;
	status_t status = info.ReadFromPackageFile(path.String());
	if (status != B_OK)
		return status;

	off_t size = 0;
	BEntry(path.String()).GetSize(&size);

	PackageInfoRef package = PackageKitUtils::CreatePackageInfo(info);
	PackageLocalInfoBuilder localInfo(package->LocalInfo());
	localInfo.WithLocalFilePath(path.String()).WithSize(size);

	StoreApp app;
	app.package = PackageInfoBuilder(package).WithLocalInfo(localInfo.BuildRef()).BuildRef();
	app.name = path;
	app.filePath = path;
	app.canInstall = true;
	PackageUtils::TitleOrName(app.package, app.title);
	PackageUtils::Summary(app.package, app.summary);
	fFiles[path] = app;
	_UpdateFiles();
	return B_OK;
}


/*!	What the computer and the sources have of the package files that were
	opened.
*/
void
StoreCatalog::_UpdateFiles()
{
	if (fFiles.empty())
		return;

	std::map<BString, InstalledPackage> installed;
	installed_packages(installed);
	std::set<BString> toOpen;
	packages_to_open(toOpen);

	std::map<BString, StoreApp>::iterator it;
	for (it = fFiles.begin(); it != fFiles.end(); it++) {
		StoreApp& app = it->second;
		const BString& name = app.package->Name();

		// the app's own name, when a source has it
		const StoreApp* known = Find(name);
		if (known != NULL)
			app.title = known->title;

		app.installed = false;
		app.canOpen = false;
		app.installedPath = "";
		app.installedVersion = BPackageVersion();

		std::map<BString, InstalledPackage>::const_iterator found = installed.find(name);
		if (found == installed.end())
			continue;
		app.installedVersion = found->second.version;
		PackageVersionRef version = PackageUtils::Version(app.package);
		if (!version.IsSet() || version->Compare(app.installedVersion) != 0)
			continue;
		app.installed = true;
		app.installedPath = found->second.path;
		app.canOpen = toOpen.find(name) != toOpen.end();
	}
}


const std::vector<StoreApp>&
StoreCatalog::Apps() const
{
	return fApps;
}


const StoreApp*
StoreCatalog::Find(const BString& name) const
{
	std::map<BString, StoreApp>::const_iterator file = fFiles.find(name);
	if (file != fFiles.end()) {
		const StoreApp& app = file->second;
		return std::addressof(app);
	}

	std::map<BString, size_t>::const_iterator it = fIndex.find(name);
	if (it == fIndex.end())
		return NULL;
	return fApps.data() + it->second;
}


int32
StoreCatalog::CountUpdates() const
{
	return fUpdates;
}


int32
StoreCatalog::CountAlsoFromR5() const
{
	return fAlsoFromR5;
}


/*static*/ std::vector<PackageInfoRef>
StoreCatalog::Versions(Model& model, const BString& name)
{
	return model.PackagesForName(name);
}


static bool
contains_word(const BString& text, const BString& word)
{
	return text.IFindFirst(word) >= 0;
}


/*static*/ int32
StoreCatalog::MatchScore(const StoreApp& app, const BString& query)
{
	BString trimmed(query);
	trimmed.Trim();
	if (trimmed.IsEmpty())
		return 0;

	BString description;
	PackageLocalizedTextRef text = app.package->LocalizedText();
	if (text.IsSet())
		description = text->Description();

	// Every word must be found in the name, the one line or what the app
	// does ("card game" finds Patience, L2).
	int32 score = 0;
	int32 start = 0;
	while (start < trimmed.Length()) {
		int32 end = trimmed.FindFirst(' ', start);
		if (end < 0)
			end = trimmed.Length();
		BString word;
		trimmed.CopyInto(word, start, end - start);
		start = end + 1;
		if (word.IsEmpty())
			continue;

		if (app.title.IFindFirst(word) == 0 || app.name.IFindFirst(word) == 0)
			score += 100;
		else if (contains_word(app.title, word) || contains_word(app.name, word))
			score += 60;
		else if (contains_word(app.summary, word))
			score += 30;
		else if (contains_word(description, word))
			score += 10;
		else
			return -1;
	}

	if (app.madeForR5)
		score += 25;
	if (app.desktop)
		score += 10;
	return score;
}


/*static*/ bool
StoreCatalog::IsR5Depot(Model& model, const BString& depotName)
{
	DepotInfoRef depot = model.DepotForName(depotName);
	return depot.IsSet() && depot->DataServer() == DATA_SERVER_R5;
}


/*static*/ bool
StoreCatalog::CanInstallFrom(Model& model, const BString& depotName)
{
	DepotInfoRef depot = model.DepotForName(depotName);
	return depot.IsSet() && !depot->IsListedWithoutRepository()
		&& depot->Identifier() != LOCAL_DEPOT_IDENTIFIER;
}


/*static*/ bool
StoreCatalog::InCategory(const StoreApp& app, const BString& code)
{
	PackageClassificationInfoRef classification = app.package->PackageClassificationInfo();
	return classification.IsSet() && classification->HasCategoryByCode(code);
}


/*static*/ BBitmap*
StoreCatalog::Icon(Model& model, const BString& name, float side)
{
	PackageIconRepositoryRef repository = model.IconRepository();
	if (!repository.IsSet())
		return NULL;

	uint32 size = static_cast<uint32>(side);
	if (size == 0)
		return NULL;

	BitmapHolderRef holder;
	if (repository->GetIcon(name, size, holder) != B_OK || !holder.IsSet()
		|| holder->Bitmap() == NULL) {
		return NULL;
	}

	return store_copy_bitmap(holder->Bitmap());
}


void
StoreCatalog::AddPicture(const ScreenshotCoordinate& coordinate, const BitmapHolderRef& picture)
{
	if (!coordinate.IsValid() || !picture.IsSet() || picture->Bitmap() == NULL)
		return;
	KeptPicture& kept = fPictures[coordinate.CacheFilename()];
	kept.picture = picture;
	kept.lastUse = ++fPictureUse;

	// a long search scrolled through would otherwise keep every screenshot
	// it showed; the least recently used goes, and comes again from the
	// disk cache when a row asks for it once more
	while (fPictures.size() > kPictureLimit) {
		std::map<BString, KeptPicture>::iterator oldest = fPictures.begin();
		std::map<BString, KeptPicture>::iterator it;
		for (it = fPictures.begin(); it != fPictures.end(); it++) {
			if (it->second.lastUse < oldest->second.lastUse)
				oldest = it;
		}
		fPictures.erase(oldest);
	}
}


const BBitmap*
StoreCatalog::Picture(const ScreenshotCoordinate& coordinate) const
{
	if (!coordinate.IsValid())
		return NULL;
	std::map<BString, KeptPicture>::iterator found
		= fPictures.find(coordinate.CacheFilename());
	if (found == fPictures.end())
		return NULL;
	found->second.lastUse = ++fPictureUse;
	return found->second.picture->Bitmap();
}


void
StoreCatalog::SetBusy(const BString& name, const BString& label)
{
	if (label.IsEmpty())
		fBusy.erase(name);
	else
		fBusy[name] = label;
}


void
StoreCatalog::AddPlans(const InstallPlanMap& plans)
{
	InstallPlanMap::const_iterator it;
	for (it = plans.begin(); it != plans.end(); it++)
		fPlans[it->first] = it->second;
}


/*static*/ PackageInfoRef
StoreCatalog::PlannedPackage(const StoreApp& app)
{
	if (app.installed)
		return app.update;
	// the planner asks the sources, and they do not have this file
	if (!app.filePath.IsEmpty())
		return PackageInfoRef();
	return app.canInstall ? app.package : PackageInfoRef();
}


const InstallPlan*
StoreCatalog::Plan(const BString& name) const
{
	const StoreApp* app = Find(name);
	if (app == NULL || !PlannedPackage(*app).IsSet())
		return NULL;
	InstallPlanMap::const_iterator found = fPlans.find(name);
	return found == fPlans.end() ? NULL : &found->second;
}


/*static*/ off_t
StoreCatalog::PlanSize(Model& model, const InstallPlan& plan)
{
	off_t total = 0;
	for (size_t i = 0; i < plan.packages.size(); i++) {
		PackageInfoRef package = model.PackageForNameAndDepot(plan.packages[i].name,
			plan.packages[i].depot);
		off_t size = package.IsSet() ? PackageUtils::Size(package) : 0;
		if (size <= 0)
			return 0;
		total += size;
	}
	return total;
}


BString
StoreCatalog::RequiresNote(const BString& name) const
{
	const StoreApp* app = Find(name);
	const InstallPlan* plan = Plan(name);
	BString note;
	if (app == NULL || app->installed || plan == NULL || plan->packages.empty())
		return note;
	static BStringFormat format(B_TRANSLATE(
		"{0, plural, one{+# package} other{+# packages}}"));
	format.Format(note, static_cast<int32>(plan->packages.size()));
	return note;
}


BString
StoreCatalog::BusyLabel(const BString& name) const
{
	std::map<BString, BString>::const_iterator found = fBusy.find(name);
	return found != fBusy.end() ? found->second : BString();
}


/*static*/ const char*
StoreCatalog::BusyText(busy_state state)
{
	switch (state) {
		case BUSY_WAITING:
			return B_TRANSLATE("Waiting…");
		case BUSY_INSTALLING:
			return B_TRANSLATE("Installing…");
		case BUSY_UPDATING:
			return B_TRANSLATE("Updating…");
		case BUSY_REMOVING:
			return B_TRANSLATE("Removing…");
		default:
			return "";
	}
}


void
StoreCatalog::MarkPictureMissing(const ScreenshotCoordinate& coordinate)
{
	if (coordinate.IsValid())
		fMissingPictures.insert(coordinate.CacheFilename());
}


bool
StoreCatalog::PictureMissing(const ScreenshotCoordinate& coordinate) const
{
	return coordinate.IsValid()
		&& fMissingPictures.find(coordinate.CacheFilename()) != fMissingPictures.end();
}


void
StoreCatalog::ForgetMissingPictures()
{
	fMissingPictures.clear();
}


/*static*/ ScreenshotCoordinate
StoreCatalog::Screenshot(const PackageInfoRef& package, int32 index)
{
	if (!package.IsSet())
		return ScreenshotCoordinate();
	PackageScreenshotInfoRef screenshots = package->ScreenshotInfo();
	if (!screenshots.IsSet() || index < 0 || index >= screenshots->Count())
		return ScreenshotCoordinate();
	ScreenshotInfoRef info = screenshots->ScreenshotAtIndex(index);
	if (!info.IsSet())
		return ScreenshotCoordinate();

	float u = be_plain_font->Size() / 12.0f;
	ScreenshotCoordinate coordinate(info->Code(), static_cast<uint32>(roundf(640 * u)),
		static_cast<uint32>(roundf(480 * u)));
	coordinate.SetDataServer(info->DataServer());
	return coordinate;
}


/*static*/ ScreenshotCoordinate
StoreCatalog::Thumbnail(const PackageInfoRef& package, int32 index)
{
	ScreenshotCoordinate full = Screenshot(package, index);
	if (!full.IsValid())
		return full;
	ScreenshotCoordinate coordinate(full.Code(), full.Width() / 2, full.Height() / 2);
	coordinate.SetDataServer(full.DataServer());
	return coordinate;
}


/*static*/ BRect
StoreCatalog::PicturePart(const PackageInfoRef& package, int32 index, const BBitmap* picture,
	float margin, bool* _whole)
{
	*_whole = false;
	if (picture == NULL)
		return BRect();
	BRect bounds = picture->Bounds();
	PackageScreenshotInfoRef screenshots;
	if (package.IsSet())
		screenshots = package->ScreenshotInfo();
	if (!screenshots.IsSet() || index < 0 || index >= screenshots->Count())
		return bounds;
	ScreenshotInfoRef info = screenshots->ScreenshotAtIndex(index);
	if (!info.IsSet() || !info->Part().IsValid() || info->Width() <= 0 || info->Height() <= 0)
		return bounds;

	BRect part = info->Part();
	if (info->PartWhole())
		part.InsetBy(-margin, -margin);
	// a server may send the picture at another size than it lists
	float scaleX = (bounds.Width() + 1) / info->Width();
	float scaleY = (bounds.Height() + 1) / info->Height();
	part.left = floorf(part.left * scaleX);
	part.top = floorf(part.top * scaleY);
	part.right = ceilf((part.right + 1) * scaleX) - 1;
	part.bottom = ceilf((part.bottom + 1) * scaleY) - 1;
	part = part & bounds;
	if (!part.IsValid())
		return bounds;
	*_whole = info->PartWhole();
	return part;
}


void
StoreCatalog::SetCardPicture(BAppearanceKit::BActionCard* card,
	const PackageInfoRef& package) const
{
	const BBitmap* picture = Picture(Screenshot(package, 0));
	bool whole = false;
	BRect part = PicturePart(package, 0, picture, kPicturePartMargin, &whole);
	card->SetPictureWhole(whole);
	if (picture == NULL || part == picture->Bounds()) {
		card->SetPicture(picture);
		return;
	}
	BBitmap* piece = store_copy_part(picture, part);
	card->SetPicture(piece != NULL ? piece : picture);
	delete piece;
}


/*static*/ BString
StoreCatalog::SizeText(off_t size)
{
	if (size <= 0)
		return BString();
	char buffer[64];
	return BString(string_for_size(static_cast<double>(size), buffer, sizeof(buffer)));
}


/*static*/ BString
StoreCatalog::VersionText(const PackageInfoRef& package)
{
	PackageVersionRef version = PackageUtils::Version(package);
	if (!version.IsSet())
		return BString();
	return version->ToString();
}


/*static*/ BString
StoreCatalog::VersionText(const BPackageVersion& version)
{
	return version.ToString();
}


/*static*/ BString
StoreCatalog::DateText(bigtime_t seconds)
{
	if (seconds <= 0)
		return BString();
	return LocaleUtils::TimestampToDateString(static_cast<uint64>(seconds) * 1000);
}
