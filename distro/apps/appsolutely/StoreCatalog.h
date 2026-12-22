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
#include "PackageInfo.h"
#include "ScreenshotCoordinate.h"


class BBitmap;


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
};


/*!	The apps of every turned-on source, built again from the model when
	it changes. Read on the window's thread only.
*/
class StoreCatalog {
public:
								StoreCatalog();

			void				Rebuild(Model& model);

	const	std::vector<StoreApp>&
								Apps() const;
	const	StoreApp*			Find(const BString& name) const;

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

			// A screenshot the server could not give: the cards of that
			// app show no picture's place, as an app without screenshots,
			// until a refresh (ForgetMissingPictures()).
			void				MarkPictureMissing(const ScreenshotCoordinate& coordinate);
			bool				PictureMissing(const ScreenshotCoordinate& coordinate) const;
			void				ForgetMissingPictures();

private:
			std::vector<StoreApp>
								fApps;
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
};


#endif // STORE_CATALOG_H
