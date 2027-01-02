/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef STORE_CATALOG_H
#define STORE_CATALOG_H


#include <String.h>
#include <SupportDefs.h>

#include <package/PackageVersion.h>

#include <map>
#include <set>
#include <vector>

#include "BitmapHolder.h"
#include "Model.h"
#include "InstallPlanner.h"
#include "PackageInfo.h"
#include "ScreenshotCoordinate.h"


class BBitmap;
namespace BAppearanceKit {
	class BActionCard;
}


// The edge of the program that stays round a piece that is shown whole, in the
// screenshot's pixels: its colour goes on beside the piece.
const float kPicturePartMargin = 6;


/*!	One app as the store shows it: the store's pick of its name (R5's
	source first, P1), and what the computer has of it.
*/
struct StoreApp {
								StoreApp();

			PackageInfoRef		package;
			BString				name;
			BString				title;
			BString				summary;
			BString				depot;
			bool				madeForR5;
				// from R5's own source (S2)
			bool				canInstall;
				// a repository serves it (not only listed)
			BString				installedPath;
				// the package file on this computer; its version can be
				// another than the store's
			bool				desktop;
				// an app a person starts, not a library or a tool
			bool				installed;
			bool				canOpen;
				// the installed package has a program in Deskbar's menu,
				// what Open starts
			BPackageKit::BPackageVersion
								installedVersion;
			off_t				installedSize;
			bigtime_t			installedTime;
				// seconds since 1970, the package file's time
			PackageInfoRef		update;
				// a newer version to update to, from the source the app
				// came from, or while that is not known from one that can
				// install it (P1, P2); unset when there is none
			bool				alsoFromR5;
				// installed from another source while R5 has it too, and
				// R5's source can install it (P3)
			BString				installedDepot;
				// the name of the source the app came from (PackageSource);
				// empty when that is not known
			BString				installedSourceId;
				// its identifier, the same as the depot's
			BString				filePath;
				// a package file the person opened (StoreCatalog::AddFile()),
				// not a package of a source
};


/*!	The apps of every turned-on source, built again from the model when
	it changes. Read on the window's thread only.
*/
class StoreCatalog {
public:
	// what an app's install, update or removal does (BusyText())
	enum busy_state {
		BUSY_WAITING		= 0,
		BUSY_INSTALLING		= 1,
		BUSY_UPDATING		= 2,
		BUSY_REMOVING		= 3,

		BUSY_STATE_COUNT	= 4
	};

								StoreCatalog();

			void				Rebuild(Model& model);

	const	std::vector<StoreApp>&
								Apps() const;
	const	StoreApp*			Find(const BString& name) const;

			// A package file the person opened (#5933). Its name here is the
			// path, which Find() takes; no package has a "/" in its name. It
			// is in none of the lists.
			status_t			AddFile(const BString& path);

			int32				CountUpdates() const;
			int32				CountAlsoFromR5() const;

			// The packages of every source for a name, in the store's order.
	static	std::vector<PackageInfoRef>
								Versions(Model& model, const BString& name);

			// A score for the order in search and categories: R5's apps
			// count more but stand among the others (P4). -1: no match.
	static	int32				MatchScore(const StoreApp& app,
									const BString& query);

	static	bool				IsR5Depot(Model& model, const BString& depot);
			// Whether a package repository serves the source: not one that
			// is only listed, nor the engine's "Local" depot.
	static	bool				CanInstallFrom(Model& model,
									const BString& depot);
	static	bool				InCategory(const StoreApp& app,
									const BString& code);

			// The app's icon at \a side, or the default package icon. The
			// caller owns the bitmap; NULL when none could be made.
	static	BBitmap*			Icon(Model& model, const BString& name,
									float side);

			// Screenshot \a index of \a package at the one size the store
			// fetches (cards, banner and app page share the cached file).
			// Not valid when there is none.
	static	ScreenshotCoordinate
								Screenshot(const PackageInfoRef& package,
									int32 index);
			// The same screenshot at half that size, for the small pictures
			// of a list row (118 by 70): a quarter of the bytes to fetch and
			// keep for each row of a long search.
	static	ScreenshotCoordinate
								Thumbnail(const PackageInfoRef& package,
									int32 index);

			// The piece of screenshot \a index that cards, rows and the
			// banner show (L27), in the pixels of \a picture. \a _whole:
			// show all of it, with up to \a margin of the screenshot's
			// pixels round it; otherwise fill the place from its top. The
			// whole picture, to fill from the top, when the server names
			// no piece.
	static	BRect				PicturePart(const PackageInfoRef& package,
									int32 index, const BBitmap* picture,
									float margin, bool* _whole);
			// Gives \a card the piece of the app's first screenshot, or no
			// picture while that is not here.
			void				SetCardPicture(
									BAppearanceKit::BActionCard* card,
									const PackageInfoRef& package) const;

	static	BString				SizeText(off_t size);
	static	BString				VersionText(const PackageInfoRef& package);
	static	BString				VersionText(
									const BPackageKit::BPackageVersion& version);
	static	BString				DateText(bigtime_t seconds);

			// Screenshots decoded off the window's thread, kept for the
			// pages (window thread only). Picture() is NULL when it has not
			// arrived, or when it was dropped: the catalog keeps the
			// kPictureLimit last used, and the cards keep their own copy.
			void				AddPicture(const ScreenshotCoordinate& coordinate,
									const BitmapHolderRef& picture);
	const	BBitmap*			Picture(const ScreenshotCoordinate& coordinate) const;
			// What an app's row buttons say while its install, update or
			// removal waits or runs ("Waiting…", "Installing…"); the
			// buttons are gray then. Empty clears it. Window thread only.
			void				SetBusy(const BString& name, const BString& label);
			BString				BusyLabel(const BString& name) const;
			// The label of each state; the lists keep room for the widest
			// (AppListView::ReserveActions()).
	static	const char*			BusyText(busy_state state);

			// What an app requires (InstallPlanner), kept by name; a new
			// plan takes the place of the old one. Window thread only.
			void				AddPlans(const InstallPlanMap& plans);
			// The plan of an install or an update that can be made now;
			// NULL when the app is up to date, or nothing is known.
	const	InstallPlan*		Plan(const BString& name) const;
			// Whether a plan can be made, and for which version.
	static	PackageInfoRef		PlannedPackage(const StoreApp& app);
			// The download of what comes with the app; 0 when the size of
			// one of them is not known.
	static	off_t				PlanSize(Model& model, const InstallPlan& plan);
			// "+13 packages" under the size in a list; empty for an app
			// that is on the computer or requires nothing else.
			BString				RequiresNote(const BString& name) const;

			// A screenshot the server could not give: the cards of that
			// app show no picture's place, as an app without screenshots,
			// until a refresh (ForgetMissingPictures()).
			void				MarkPictureMissing(const ScreenshotCoordinate& coordinate);
			bool				PictureMissing(const ScreenshotCoordinate& coordinate) const;
			void				ForgetMissingPictures();

private:
			void				_UpdateFiles();

private:
			std::vector<StoreApp>
								fApps;
			std::map<BString, StoreApp>
								fFiles;
			std::map<BString, size_t>
								fIndex;
			int32				fUpdates;
			int32				fAlsoFromR5;
			struct KeptPicture {
				BitmapHolderRef	picture;
				uint32			lastUse;
			};
			mutable std::map<BString, KeptPicture>
								fPictures;
			mutable uint32		fPictureUse;
			std::set<BString>	fMissingPictures;
			std::map<BString, BString>
								fBusy;
			InstallPlanMap		fPlans;
};


#endif // STORE_CATALOG_H
