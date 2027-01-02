/*
 * Copyright 2005-2025 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT license.
 *
 * Authors:
 *		Augustin Cavalier <waddlesplash>
 *		DarkWyrm <bpmagic@columbus.rr.com>
 *		René Gollent
 *		John Scipione, jscipione@gmail.com
 *		Wim van der Meer <WPJvanderMeer@gmail.com>
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */


#include "AboutContent.h"

#include <ctype.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <map>
#include <string>

#include <Application.h>
#include <Catalog.h>
#include <Collator.h>
#include <File.h>
#include <FindDirectory.h>
#include <Font.h>
#include <fs_attr.h>
#include <InterfaceDefs.h>
#include <Language.h>
#include <List.h>
#include <Locale.h>
#include <LocaleRoster.h>
#include <Message.h>
#include <Path.h>
#include <PathFinder.h>
#include <Resources.h>
#include <String.h>
#include <StringList.h>
#include <TextView.h>

#include <AppMisc.h>
#include <AutoDeleterPosix.h>

#include "Credits.h"
#include "HyperTextActions.h"
#include "HyperTextView.h"
#include "Utilities.h"


#ifndef LINE_MAX
#define LINE_MAX 2048
#endif


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "AboutWindow"


namespace R5About {


static const rgb_color kIdealHaikuGreen = { 42, 131, 36, 255 };
static const rgb_color kIdealHaikuOrange = { 255, 69, 0, 255 };
static const rgb_color kIdealHaikuYellow = { 255, 176, 0, 255 };
static const rgb_color kIdealBeOSBlue = { 0, 0, 200, 255 };
static const rgb_color kIdealBeOSRed = { 200, 0, 0, 255 };

static const char* kBSDTwoClause = B_TRANSLATE_MARK("BSD (2-clause)");
static const char* kBSDThreeClause = B_TRANSLATE_MARK("BSD (3-clause)");
static const char* kBSDFourClause = B_TRANSLATE_MARK("BSD (4-clause)");
static const char* kGPLv2 = B_TRANSLATE_MARK("GNU GPL v2");
static const char* kGPLv3 = B_TRANSLATE_MARK("GNU GPL v3");
static const char* kLGPLv2 = B_TRANSLATE_MARK("GNU LGPL v2");
static const char* kLGPLv21 = B_TRANSLATE_MARK("GNU LGPL v2.1");
#ifdef __i386__
static const char* kIntel2xxxFirmware = B_TRANSLATE_MARK("Intel (2xxx firmware)");
static const char* kIntelFirmware = B_TRANSLATE_MARK("Intel WiFi Firmware");
static const char* kMarvellFirmware = B_TRANSLATE_MARK("Marvell (firmware)");
static const char* kRalinkFirmware = B_TRANSLATE_MARK("Ralink WiFi Firmware");
#endif


static int
TranslationComparator(const void* left, const void* right)
{
	const Translation* leftTranslation = *(const Translation**)left;
	const Translation* rightTranslation = *(const Translation**)right;

	BLanguage* language;
	BString leftName;
	if (BLocaleRoster::Default()->GetLanguage(leftTranslation->languageCode,
			&language) == B_OK) {
		language->GetName(leftName);
		delete language;
	} else
		leftName = leftTranslation->languageCode;

	BString rightName;
	if (BLocaleRoster::Default()->GetLanguage(rightTranslation->languageCode,
			&language) == B_OK) {
		language->GetName(rightName);
		delete language;
	} else
		rightName = rightTranslation->languageCode;

	BCollator collator;
	BLocale::Default()->GetCollator(&collator);
	return collator.Compare(leftName.String(), rightName.String());
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static BString
LoadAboutResourceText(const char* resourceName)
{
	BString text;
	BResources* resources = BApplication::AppResources();
	if (resources != NULL) {
		size_t size = 0;
		const void* data = resources->LoadResource(B_STRING_TYPE,
			resourceName, &size);
		if (data != NULL && size > 0)
			text.SetTo(static_cast<const char*>(data), (int32)size);
	}
	if (text.IsEmpty()) {
		// When called from a Settings add-on, read from AboutSystem's binary.
		BPath path;
		if (find_directory(B_SYSTEM_APPS_DIRECTORY, &path) != B_OK)
			path.SetTo("/boot/system/apps");
		path.Append("AboutSystem");
		BFile file(path.Path(), B_READ_ONLY);
		BResources aboutResources;
		if (file.InitCheck() == B_OK && aboutResources.SetTo(&file) == B_OK) {
			size_t size = 0;
			const void* data = aboutResources.LoadResource(B_STRING_TYPE,
				resourceName, &size);
			if (data != NULL && size > 0)
				text.SetTo(static_cast<const char*>(data), (int32)size);
		}
	}
	if (text.Length() > 0 && text[text.Length() - 1] == '\0')
		text.Truncate(text.Length() - 1);
	return text;
}
// SPDX-SnippetEnd


static status_t
GetLicensePath(const char* license, BPath& path)
{
	BPathFinder pathFinder;
	BStringList paths;
	struct stat st;

	status_t error = pathFinder.FindPaths(B_FIND_PATH_DATA_DIRECTORY,
		"licenses", paths);

	for (int i = 0; i < paths.CountStrings(); ++i) {
		if (error == B_OK && path.SetTo(paths.StringAt(i)) == B_OK
			&& path.Append(license) == B_OK
			&& lstat(path.Path(), &st) == 0) {
			return B_OK;
		}
	}

	path.Unset();
	return B_ENTRY_NOT_FOUND;
}


static void
AddCopyrightEntry(HyperTextView* view, const TextColors& colors,
	const char* name, const char* text, const StringVector& licenses,
	const StringVector& sources, const char* url)
{
	if (view == NULL)
		return;

	BFont font(be_bold_font);
	font.SetFace(B_BOLD_FACE | B_ITALIC_FACE);

	view->SetFontAndColor(&font, B_FONT_ALL, &colors.yellow);
	view->Insert(name);
	view->Insert("\n");
	view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
	view->Insert(text);
	view->Insert("\n");

	if (licenses.CountStrings() > 0) {
		if (licenses.CountStrings() > 1)
			view->Insert(B_TRANSLATE("Licenses: "));
		else
			view->Insert(B_TRANSLATE("License: "));

		for (int32 i = 0; i < licenses.CountStrings(); i++) {
			const char* license = licenses.StringAt(i);
			if (i > 0)
				view->Insert(", ");

			BString licenseName;
			BString licenseURL;
			parse_named_url(license, licenseName, licenseURL);

			BPath licensePath;
			if (GetLicensePath(licenseURL, licensePath) == B_OK) {
				view->InsertHyperText(B_TRANSLATE_NOCOLLECT(licenseName),
					new OpenFileAction(licensePath.Path()));
			} else
				view->Insert(licenseName);
		}
		view->Insert("\n");
	}

	if (sources.CountStrings() > 0) {
		view->Insert(B_TRANSLATE("Source Code: "));

		for (int32 i = 0; i < sources.CountStrings(); i++) {
			const char* source = sources.StringAt(i);
			if (i > 0)
				view->Insert(", ");

			BString urlName;
			BString urlAddress;
			parse_named_url(source, urlName, urlAddress);

			view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.link);
			view->InsertHyperText(urlName, new URLAction(urlAddress));
		}
		view->Insert("\n");
	}

	if (url != NULL) {
		BString urlName;
		BString urlAddress;
		parse_named_url(url, urlName, urlAddress);

		view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.link);
		view->InsertHyperText(urlName, new URLAction(urlAddress));
		view->Insert("\n");
	}

	view->Insert("\n");
}


typedef std::map<std::string, PackageCredit*> PackageCreditMap;


static void
AddPackageCredit(PackageCreditMap& map, const PackageCredit& package)
{
	if (!package.IsValid())
		return;

	PackageCreditMap::iterator it = map.find(package.PackageName());
	if (it != map.end()) {
		PackageCredit* oldPackage = it->second;
		if (!package.IsBetterThan(*oldPackage))
			return;
		map.erase(it);
		delete oldPackage;
	}

	map[package.PackageName()] = new PackageCredit(package);
}


static void
AddCopyrightsFromAttribute(PackageCreditMap& map)
{
#ifdef __HAIKU__
	int attrFD = -1;
	char appPath[B_PATH_NAME_LENGTH];
	if (BPrivate::get_app_path(appPath) == B_OK) {
		int appFD = open(appPath, O_RDONLY);
		if (appFD >= 0) {
			attrFD = fs_fopen_attr(appFD, "COPYRIGHTS", B_STRING_TYPE, O_RDONLY);
			close(appFD);
		}
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (attrFD < 0) {
		BPath path;
		if (find_directory(B_SYSTEM_APPS_DIRECTORY, &path) != B_OK)
			path.SetTo("/boot/system/apps");
		path.Append("AboutSystem");
		int aboutFD = open(path.Path(), O_RDONLY);
		if (aboutFD >= 0) {
			attrFD = fs_fopen_attr(aboutFD, "COPYRIGHTS", B_STRING_TYPE,
				O_RDONLY);
			close(aboutFD);
		}
	}
	// SPDX-SnippetEnd
	if (attrFD < 0)
		return;

	FileCloser attrFile(fdopen(attrFD, "r"));
	if (!attrFile.IsSet()) {
		close(attrFD);
		return;
	}

	BMessage package;
	BString fieldName;
	BString fieldValue;
	char lineBuffer[LINE_MAX];
	while (char* line = fgets(lineBuffer, sizeof(lineBuffer), attrFile.Get())) {
		size_t lineLen = strlen(line);
		if (lineLen > 0 && line[lineLen - 1] == '\n')
			line[--lineLen] = '\0';

		if (lineLen == 0 || !isspace(line[0])) {
			if (fieldName.Length() > 0) {
				fieldValue = trim_string(fieldValue.String(),
					fieldValue.Length());
				package.AddString(fieldName.String(), fieldValue);
				fieldName = "";
			}
		} else if (fieldName.Length() > 0) {
			fieldValue += line;
			continue;
		} else
			continue;

		if (lineLen == 0)
			continue;

		char* colon = strchr(line, ':');
		if (colon == NULL)
			continue;

		fieldName = trim_string(line, colon - line);
		if (fieldName.Length() == 0)
			continue;

		fieldValue = colon + 1;

		if (fieldName == "Package") {
			AddPackageCredit(map, PackageCredit(package));
			package.MakeEmpty();
		}
	}

	AddPackageCredit(map, PackageCredit(package));
#endif
}


static void
InsertCopyrightEntries(HyperTextView* view, const TextColors& colors)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// VirtualBox and AirPlay are entries of distro/about/licenses.txt, with
	// everything else R5 adds (FillLicenses()).
	// SPDX-SnippetEnd

	AddCopyrightEntry(view, colors, "The GNU Project",
		B_TRANSLATE("Contains software from the GNU Project, "
		"released under the GPL and LGPL licenses:\n"
		"GNU C Library, "
		"GNU coretools, diffutils, findutils, "
		"sharutils, gawk, bison, m4, make, "
		"wget, ncurses, termcap, "
		"Bourne Again Shell.\n"
		COPYRIGHT_STRING "The Free Software Foundation."),
		StringVector(kLGPLv21, kGPLv2, kGPLv3, NULL),
		StringVector(),
		"https://www.gnu.org");

	AddCopyrightEntry(view, colors, "The FreeBSD Project",
		B_TRANSLATE("Contains software from the FreeBSD Project, "
		"released under the BSD license:\n"
		"ftpd, ping, telnet, telnetd, traceroute, and various network drivers\n"
		COPYRIGHT_STRING "1994-2024 The FreeBSD Project. "
		"All rights reserved."),
		StringVector(kBSDTwoClause, kBSDThreeClause, kBSDFourClause, NULL),
		StringVector(),
		"https://www.freebsd.org");

	AddCopyrightEntry(view, colors, "The NetBSD Project",
		B_TRANSLATE("Contains software developed by the NetBSD "
		"Foundation, Inc. and its contributors:\n"
		"netresolv\n"
		COPYRIGHT_STRING "1998-2023 The NetBSD Project, "
		COPYRIGHT_STRING "2004-2009 by Internet Systems Consortium, Inc. (\"ISC\"), "
		COPYRIGHT_STRING "1996-2003 by Internet Software Consortium. "
		"All rights reserved."),
		StringVector("ISC", kBSDTwoClause, kBSDThreeClause, NULL),
		StringVector(),
		"https://www.netbsd.org");

	PackageCreditMap packageCredits;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	AddPackageCredit(packageCredits, PackageCredit("FFmpeg")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "2000-2026 Fabrice "
			"Bellard and the FFmpeg developers."))
		.SetLicense(kLGPLv21)
		.SetURL("https://www.ffmpeg.org"));
	// SPDX-SnippetEnd

	AddPackageCredit(packageCredits, PackageCredit("AntiGrain Geometry")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "2002-2006 Maxim "
			"Shemanarev (McSeem)."))
		.SetLicenses("Anti-Grain Geometry", kBSDThreeClause, NULL)
		.SetURL("https://agg.sourceforge.net/antigrain.com"));

	AddPackageCredit(packageCredits, PackageCredit("FreeType2")
		.SetCopyrights(B_TRANSLATE(COPYRIGHT_STRING "1996-2002, 2006 "
			"David Turner, Robert Wilhelm and Werner Lemberg."),
			COPYRIGHT_STRING "2014 The FreeType Project. "
			"All rights reserved.",
			NULL)
		.SetLicense("FreeType")
		.SetURL("https://www.freetype.org"));

	AddPackageCredit(packageCredits, PackageCredit("Mesa")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "1999-2006 Brian Paul. "
			"Mesa3D Project. All rights reserved."))
		.SetLicense("MIT")
		.SetURL("https://www.mesa3d.org"));

	AddPackageCredit(packageCredits, PackageCredit("GLUT")
		.SetCopyrights(B_TRANSLATE(COPYRIGHT_STRING "1994-1997 Mark Kilgard. "
			"All rights reserved."),
			COPYRIGHT_STRING "1997 Be Inc.",
			COPYRIGHT_STRING "1999 Jake Hamby.",
			NULL)
		.SetLicense("MIT")
		.SetURL("https://www.opengl.org/resources/libraries/glut"));

	AddPackageCredit(packageCredits, PackageCredit("BRegion backend (XFree86)")
		.SetCopyrights(COPYRIGHT_STRING "1987-1988, 1998 The Open Group.",
			B_TRANSLATE(COPYRIGHT_STRING "1987-1988 Digital Equipment "
			"Corporation, Maynard, Massachusetts.\n"
			"All rights reserved."),
			NULL)
		.SetLicenses("OpenGroup", "DEC", NULL)
		.SetURL("https://xfree86.org"));

	AddPackageCredit(packageCredits, PackageCredit("Bitstream Charter font")
		.SetCopyrights(COPYRIGHT_STRING "1989-1992 Bitstream Inc.,"
			"Cambridge, MA.",
			B_TRANSLATE("BITSTREAM CHARTER is a registered trademark of "
				"Bitstream Inc."),
			NULL)
		.SetLicense("Bitstream Charter"));

	AddPackageCredit(packageCredits, PackageCredit("Noto fonts")
		.SetCopyrights(B_TRANSLATE(COPYRIGHT_STRING
			"2012-2016 Google Internationalization team."),
			NULL)
		.SetLicense("SIL Open Font Licence v1.1")
		.SetURL("https://fonts.google.com/noto"));

	AddPackageCredit(packageCredits, PackageCredit("expat")
		.SetCopyrights(B_TRANSLATE(COPYRIGHT_STRING "1998-2000 Thai "
			"Open Source Software Center Ltd and Clark Cooper."),
			B_TRANSLATE(COPYRIGHT_STRING "2001-2003 Expat maintainers."),
			NULL)
		.SetLicense("Expat")
		.SetURL("https://libexpat.github.io"));

	AddPackageCredit(packageCredits, PackageCredit("zlib")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "1995-2004 Jean-loup "
			"Gailly and Mark Adler."))
		.SetLicense("Zlib")
		.SetURL("https://www.zlib.net"));

	AddPackageCredit(packageCredits, PackageCredit("Info-ZIP")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "1990-2002 Info-ZIP. "
			"All rights reserved."))
		.SetLicense("Info-ZIP")
		.SetURL("https://infozip.sourceforge.net"));

	AddPackageCredit(packageCredits, PackageCredit("bzip2")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "1996-2005 Julian R "
			"Seward. All rights reserved."))
		.SetLicense(kBSDFourClause)
		.SetURL("http://bzip.org"));

	AddPackageCredit(packageCredits, PackageCredit("ACPI Component Architecture (ACPICA)")
		.SetCopyright(COPYRIGHT_STRING "1999-2026 Intel Corp.")
		.SetLicense("Intel (ACPICA)")
		.SetURL("https://www.intel.com/content/www/us/en/developer/topic-technology/open/acpica/overview.html"));

	AddPackageCredit(packageCredits, PackageCredit("libpng")
		.SetCopyright(COPYRIGHT_STRING "1995-2017 libpng authors")
		.SetLicense("LibPNG")
		.SetURL("http://www.libpng.org"));

	AddPackageCredit(packageCredits, PackageCredit("libjpeg")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "1994-2009, Thomas G. "
			"Lane, Guido Vollbeding. This software is based in part on the "
			"work of the Independent JPEG Group."))
		.SetLicense("LibJPEG")
		.SetURL("https://www.ijg.org"));

	AddPackageCredit(packageCredits, PackageCredit("libprint")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "1999-2000 Y.Takagi. "
			"All rights reserved.")));

	AddPackageCredit(packageCredits, PackageCredit("Cortex")
		.SetCopyright(COPYRIGHT_STRING "1999-2000 Eric Moon.")
		.SetLicense(kBSDThreeClause)
		.SetURL("https://cortex.sourceforge.net/documentation"));

	AddPackageCredit(packageCredits, PackageCredit("FluidSynth")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "2003 Peter Hanappe "
			"and others."))
		.SetLicense(kLGPLv2)
		.SetURL("https://www.fluidsynth.org"));

	AddPackageCredit(packageCredits, PackageCredit("Xiph.org Foundation")
		.SetCopyrights("libvorbis, libogg, libtheora, libspeex",
			B_TRANSLATE(COPYRIGHT_STRING "1994-2008 Xiph.Org. "
			"All rights reserved."), NULL)
		.SetLicense(kBSDThreeClause)
		.SetURL("https://www.xiph.org"));

	AddPackageCredit(packageCredits, PackageCredit("libmatroska")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "2002-2003 Steve Lhomme. "
			"All rights reserved."))
		.SetLicense(kLGPLv21)
		.SetURL("https://www.matroska.org"));

	AddPackageCredit(packageCredits, PackageCredit("CQuantizer")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "1996-1997 Jeff Prosise. "
			"All rights reserved."))
		.SetLicense("CQuantizer")
		.SetURL("https://jacobfilipp.com/MSJ/wicked1097.html"));

	AddPackageCredit(packageCredits, PackageCredit("MAPM")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "1999-2007 Michael C. "
			"Ring. All rights reserved."))
		.SetLicense("MAPM")
		.SetURL("https://github.com/LuaDist/mapm"));

	AddPackageCredit(packageCredits, PackageCredit("MkDepend")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "1995-2001 Lars Düning. "
			"All rights reserved."))
		.SetLicense("MIT")
		.SetURL("https://ftp.sunet.se/mirror/media/Oakvalley/soamc/001/Raw_Datafiles/04_LHA-STD/08/Part00442/6be4_8-04-08.dat"));

	AddPackageCredit(packageCredits, PackageCredit("libhttpd")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "1995, 1998-2001 "
			"Jef Poskanzer. All rights reserved."))
		.SetLicense(kBSDTwoClause)
		.SetURL("https://www.acme.com/software/thttpd"));

	AddPackageCredit(packageCredits, PackageCredit("Zydis")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "2014-2024 Florian Bernd "
			"and Joel Höner. All rights reserved."))
		.SetLicense("MIT")
		.SetURL("https://zydis.re/"));

#ifdef __i386__
	AddPackageCredit(packageCredits, PackageCredit("Intel PRO/Wireless 2100 & 2200BG firmwares")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "2003-2006 "
			"Intel Corporation. All rights reserved."))
		.SetLicense(kIntel2xxxFirmware)
		.SetURL("http://www.intellinuxwireless.org"));

	AddPackageCredit(packageCredits,
		PackageCredit("Intel PRO/Wireless network adapter firmwares")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "2006-2015 "
			"Intel Corporation. All rights reserved."))
		.SetLicense(kIntelFirmware)
		.SetURL("http://www.intellinuxwireless.org"));

	AddPackageCredit(packageCredits, PackageCredit("Marvell 88w8363")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "2007-2009 "
			"Marvell Semiconductor, Inc. All rights reserved."))
		.SetLicense(kMarvellFirmware)
		.SetURL("https://www.marvell.com"));

	AddPackageCredit(packageCredits, PackageCredit("Ralink Firmware RT2501/RT2561/RT2661")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "2007 "
			"Ralink Technology Corporation. All rights reserved."))
		.SetLicense(kRalinkFirmware));
#endif

	AddPackageCredit(packageCredits, PackageCredit("Gutenprint")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING
			"1999-2010 by the authors of Gutenprint. All rights reserved."))
		.SetLicense(kGPLv2)
		.SetURL("https://gimp-print.sourceforge.io"));

	AddPackageCredit(packageCredits, PackageCredit("libwebp")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING
			"2010-2011 Google Inc. All rights reserved."))
		.SetLicense(kBSDThreeClause)
		.SetURL("https://www.webmproject.org/code/#webp-repositories"));

	AddPackageCredit(packageCredits, PackageCredit("libavif")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING
			"2019 Joe Drago. All rights reserved."))
		.SetLicense(kBSDThreeClause)
		.SetURL("https://github.com/AOMediaCodec/libavif"));

	AddPackageCredit(packageCredits, PackageCredit("GTF")
		.SetCopyright(B_TRANSLATE("2001 by Andy Ritger based on the "
			"Generalized Timing Formula"))
		.SetLicense(kBSDThreeClause)
		.SetURL("https://gtf.sourceforge.net"));

	AddPackageCredit(packageCredits, PackageCredit("libqrencode")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "2006-2012 Kentaro Fukuchi"))
		.SetLicense(kLGPLv21)
		.SetURL("https://fukuchi.org/works/qrencode"));

	AddPackageCredit(packageCredits, PackageCredit("scrypt")
		.SetCopyright(B_TRANSLATE(COPYRIGHT_STRING "2009 Colin Percival"))
		.SetLicense(kBSDTwoClause)
		.SetURL("https://www.tarsnap.com/scrypt.html"));

	AddCopyrightsFromAttribute(packageCredits);

	if (!packageCredits.empty()) {
		PackageCredit** packages = new PackageCredit*[packageCredits.size()];
		int32 count = 0;
		for (PackageCreditMap::iterator it = packageCredits.begin();
			it != packageCredits.end(); ++it) {
			packages[count++] = it->second;
		}
		if (count > 1) {
			std::sort(packages, packages + count,
				&PackageCredit::NameLessInsensitive);
		}
		BString text;
		for (int32 i = 0; i < count; i++) {
			PackageCredit* package = packages[i];
			text.SetTo(package->CopyrightAt(0));
			int32 c = package->CountCopyrights();
			for (int32 j = 1; j < c; j++)
				text << "\n" << package->CopyrightAt(j);

			AddCopyrightEntry(view, colors, package->PackageName(),
				text.String(), package->Licenses(), package->Sources(),
				package->URL());
		}
		delete[] packages;
		for (PackageCreditMap::iterator it = packageCredits.begin();
			it != packageCredits.end(); ++it) {
			delete it->second;
		}
	}
}


TextColors
DefaultColors()
{
	TextColors colors;
	colors.text = ui_color(B_DOCUMENT_TEXT_COLOR);
	colors.link = ui_color(B_LINK_TEXT_COLOR);
	colors.orange = mix_color(colors.text, kIdealHaikuOrange, 191);
	colors.green = mix_color(colors.text, kIdealHaikuGreen, 191);
	colors.yellow = mix_color(colors.text, kIdealHaikuYellow, 191);
	colors.red = mix_color(colors.text, kIdealBeOSRed, 191);
	colors.blue = mix_color(colors.text, kIdealBeOSBlue, 191);
	return colors;
}


void
UpdateTextViewColors(BTextView* view, const TextColors& oldColors,
	const TextColors& newColors)
{
	if (view == NULL)
		return;
	text_run_array* runArray = view->RunArray(0, INT32_MAX);
	if (runArray == NULL)
		return;
	for (int32 i = 0; i < runArray->count; i++) {
		if (runArray->runs[i].color == oldColors.text)
			runArray->runs[i].color = newColors.text;
		else if (runArray->runs[i].color == oldColors.link)
			runArray->runs[i].color = newColors.link;
		else if (runArray->runs[i].color == oldColors.orange
			|| runArray->runs[i].color == kIdealHaikuOrange)
			runArray->runs[i].color = newColors.orange;
		else if (runArray->runs[i].color == oldColors.green
			|| runArray->runs[i].color == kIdealHaikuGreen)
			runArray->runs[i].color = newColors.green;
		else if (runArray->runs[i].color == oldColors.yellow
			|| runArray->runs[i].color == kIdealHaikuYellow)
			runArray->runs[i].color = newColors.yellow;
		else if (runArray->runs[i].color == oldColors.red
			|| runArray->runs[i].color == kIdealBeOSRed)
			runArray->runs[i].color = newColors.red;
		else if (runArray->runs[i].color == oldColors.blue
			|| runArray->runs[i].color == kIdealBeOSBlue)
			runArray->runs[i].color = newColors.blue;
	}
	view->SetRunArray(0, INT32_MAX, runArray);
	view->FreeRunArray(runArray);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
void
FillWhatsNew(HyperTextView* view, const TextColors& colors)
{
	if (view == NULL)
		return;
	BString text = LoadAboutResourceText("r5_whatsnew");
	if (text.IsEmpty())
		text = B_TRANSLATE("No notes in this build.");

	BFont headingFont(be_bold_font);
	headingFont.SetSize(headingFont.Size() + 2);

	int32 start = 0;
	while (start < text.Length()) {
		int32 end = text.FindFirst('\n', start);
		if (end < 0)
			end = text.Length();
		BString line;
		text.CopyInto(line, start, end - start);
		if (line.FindFirst("R5 ") == 0)
			view->SetFontAndColor(&headingFont, B_FONT_ALL, &colors.green);
		else
			view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
		view->Insert(line);
		view->Insert("\n");
		if (end >= text.Length())
			break;
		start = end + 1;
	}
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static void
InsertR5Contributors(HyperTextView* view, const TextColors& colors)
{
	// Same label style as "Current maintainers:" in the Haiku part below.
	BFont labelFont(be_bold_font);
	labelFont.SetFace(B_BOLD_FACE | B_ITALIC_FACE);

	// The R5 team made R5; the people below contributed from outside it.
	view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
	view->Insert(B_TRANSLATE(
		"Made by the R5 Operating System Contributors.\n\n"));

	view->SetFontAndColor(&labelFont, B_FONT_ALL, &colors.orange);
	view->Insert(B_TRANSLATE("Outside contributors:\n"));
	view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
	view->Insert("Janos Szenfner, jesse\n\n");

	// The authors credited in THIRD_PARTY_NOTICES.md for code R5 took
	// from these systems.
	view->SetFontAndColor(&labelFont, B_FONT_ALL, &colors.orange);
	view->Insert(B_TRANSLATE("Code from other Haiku-based systems:\n"));
	view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
	view->Insert(
		"RenkuOS: rainygirl, David Beckman, rations, atomozero, "
			"Mas Ahmad Muhammad, Bryan Irvine, duncanmcqueen, idumych, "
			"Felipe De Bene\n"
		"air/OS: jmgasper, Felipe De Bene, Ian\n"
		"haiku-pi: Witold Bołt\n"
		"IPP Everywhere: Il Felice\n\n");
}
// SPDX-SnippetEnd


void
FillCredits(HyperTextView* view, const TextColors& colors, bool settingsIntro,
	bool includeCopyrights)
{
	if (view == NULL)
		return;

	BFont font(be_bold_font);
	font.SetSize(font.Size() + 4);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (settingsIntro) {
		view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
		view->Insert(B_TRANSLATE(
			"R5 is built on Haiku. Thanks to the Haiku project and everyone "
			"who contributes to it.\n\n"));
		view->SetFontAndColor(&font, B_FONT_ALL, &colors.green);
		view->Insert("R5 Operating System\n");
		InsertR5Contributors(view, colors);
		view->SetFontAndColor(&font, B_FONT_ALL, &colors.green);
	} else {
#ifndef HAIKU_DISTRO_COMPATIBILITY_OFFICIAL
		view->SetFontAndColor(&font, B_FONT_ALL, &colors.green);
		view->Insert("R5 Operating System\n");
		view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
		view->Insert(B_TRANSLATE(
			"R5 is based on Haiku, but it is not the official distribution "
			"from the Haiku Project. R5 is not associated with the Haiku "
			"Project.\n\n"));
		InsertR5Contributors(view, colors);
		view->SetFontAndColor(&font, B_FONT_ALL, &colors.green);
#else
		view->SetFontAndColor(&font, B_FONT_ALL, &colors.green);
#endif
	}
	// SPDX-SnippetEnd
	view->Insert("Haiku\n");

	time_t now = ::time(NULL);
	struct tm* tm = localtime(&now);
	int32 year = tm != NULL ? tm->tm_year + 1900 : 2026;
	if (year < 2008)
		year = 2008;
	BString text;
	text.SetToFormat(
		B_TRANSLATE(COPYRIGHT_STRING "2001-%" B_PRId32 " The Haiku project. "),
		year);

	view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
	view->Insert(text.String());
	view->Insert(B_TRANSLATE("The copyright to the Haiku code is "
		"property of Haiku, Inc. or of the respective authors where expressly "
		"noted in the source. Haiku" B_UTF8_REGISTERED
		" and the HAIKU logo" B_UTF8_REGISTERED
		" are registered trademarks of Haiku, Inc."
		"\n\n"));

	view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.link);
	view->InsertHyperText(B_TRANSLATE("Visit the Haiku website"),
		new URLAction("https://www.haiku-os.org"));
	view->Insert("\n");
	view->InsertHyperText(B_TRANSLATE("Make a donation"),
		new URLAction("https://www.haiku-inc.org/donate"));
	view->Insert("\n\n");

	font.SetSize(be_bold_font->Size());
	font.SetFace(B_BOLD_FACE | B_ITALIC_FACE);

	view->SetFontAndColor(&font, B_FONT_ALL, &colors.orange);
	view->Insert(B_TRANSLATE("Current maintainers:\n"));
	view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
	view->Insert(kCurrentMaintainers);

	view->SetFontAndColor(&font, B_FONT_ALL, &colors.orange);
	view->Insert(B_TRANSLATE("Past maintainers:\n"));
	view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
	view->Insert(kPastMaintainers);

	view->SetFontAndColor(&font, B_FONT_ALL, &colors.orange);
	view->Insert(B_TRANSLATE("Website & marketing:\n"));
	view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
	view->Insert(kWebsiteTeam);

	view->SetFontAndColor(&font, B_FONT_ALL, &colors.orange);
	view->Insert(B_TRANSLATE("Past website & marketing:\n"));
	view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
	view->Insert(kPastWebsiteTeam);

	view->SetFontAndColor(&font, B_FONT_ALL, &colors.orange);
	view->Insert(B_TRANSLATE("Testing and bug triaging:\n"));
	view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
	view->Insert(kTestingTeam);

	view->SetFontAndColor(&font, B_FONT_ALL, &colors.orange);
	view->Insert(B_TRANSLATE("Contributors:\n"));
	view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
	view->Insert(kContributors);
	view->Insert(B_TRANSLATE("\n" B_UTF8_ELLIPSIS
		"and probably some more we forgot to mention (sorry!)\n\n"));

	view->SetFontAndColor(&font, B_FONT_ALL, &colors.orange);
	view->Insert(B_TRANSLATE("Translations:\n"));

	BLanguage* lang;
	BString langName;

	BList sortedTranslations;
	for (uint32 i = 0; i < kNumberOfTranslations; i++) {
		const Translation* translation = &kTranslations[i];
		sortedTranslations.AddItem((void*)translation);
	}
	sortedTranslations.SortItems(TranslationComparator);

	for (uint32 i = 0; i < kNumberOfTranslations; i++) {
		const Translation& translation
			= *(const Translation*)sortedTranslations.ItemAt(i);

		langName.Truncate(0);
		if (BLocaleRoster::Default()->GetLanguage(translation.languageCode,
				&lang) == B_OK) {
			lang->GetName(langName);
			delete lang;
		} else
			langName.Append(translation.languageCode);

		view->SetFontAndColor(&font, B_FONT_ALL, &colors.green);
		view->Insert("\n");
		view->Insert(langName);
		view->Insert("\n");
		view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
		view->Insert(translation.names);
	}

	view->SetFontAndColor(&font, B_FONT_ALL, &colors.orange);
	view->Insert(B_TRANSLATE("\n\nSpecial thanks to:\n"));

	view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
	BString beosCredits(B_TRANSLATE(
		"Be Inc. and its developer team, for having created BeOS!\n\n"));
	int32 beosOffset = beosCredits.FindFirst("BeOS");
	view->Insert(beosCredits.String(),
		(beosOffset < 0) ? beosCredits.Length() : beosOffset);
	if (beosOffset > -1) {
		view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.blue);
		view->Insert("B");
		view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.red);
		view->Insert("e");
		view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
		beosCredits.Remove(0, beosOffset + 2);
		view->Insert(beosCredits.String(), beosCredits.Length());
	}
	view->Insert(B_TRANSLATE("Travis Geiselbrecht (and his NewOS kernel)\n"));
	view->Insert(B_TRANSLATE("Michael Phipps (project founder)\n\n"));
	view->Insert(B_TRANSLATE("The HaikuPorts team\n"));
	view->Insert(B_TRANSLATE("The Haikuware team and their bounty program\n"));
	view->Insert(B_TRANSLATE("The BeGeistert team\n"));
	view->Insert(B_TRANSLATE("Google and their Google Summer of Code and "
		"Google Code In programs\n"));
	view->Insert(B_TRANSLATE("The University of Auckland and Christof "
		"Lutteroth\n\n"));
	view->Insert(B_TRANSLATE(B_UTF8_ELLIPSIS
		"and the many people making donations!\n"));

	if (!includeCopyrights)
		return;

	BPath mitPath;
	GetLicensePath("MIT", mitPath);
	BPath lgplPath;
	GetLicensePath("GNU LGPL v2.1", lgplPath);

	font.SetSize(be_bold_font->Size() + 4);
	font.SetFace(B_BOLD_FACE);
	view->SetFontAndColor(&font, B_FONT_ALL, &colors.green);
	view->Insert(B_TRANSLATE("\n\nCopyrights\n\n"));

	BString haikuLicense = B_TRANSLATE_COMMENT("The code that is unique to "
		"Haiku, especially the kernel and all code that applications may link "
		"against, is distributed under the terms of the <MIT license>. "
		"Some system libraries contain third party code distributed under the "
		"<LGPL license>. You can find the copyrights to third party code below."
		"\n\n", "<MIT license> and <LGPL license> aren't variables and can be "
		"translated. However, please, don't remove < and > as they're needed "
		"as placeholders for proper hypertext functionality.");
	int32 licensePart1 = haikuLicense.FindFirst("<");
	int32 licensePart2 = haikuLicense.FindFirst(">");
	int32 licensePart3 = haikuLicense.FindLast("<");
	int32 licensePart4 = haikuLicense.FindLast(">");
	if (licensePart1 >= 0 && licensePart2 > licensePart1
		&& licensePart3 > licensePart2 && licensePart4 > licensePart3) {
		BString part;
		haikuLicense.CopyInto(part, 0, licensePart1);
		view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
		view->Insert(part);

		part.Truncate(0);
		haikuLicense.CopyInto(part, licensePart1 + 1,
			licensePart2 - 1 - licensePart1);
		view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.link);
		view->InsertHyperText(part, new OpenFileAction(mitPath.Path()));

		part.Truncate(0);
		haikuLicense.CopyInto(part, licensePart2 + 1,
			licensePart3 - 1 - licensePart2);
		view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
		view->Insert(part);

		part.Truncate(0);
		haikuLicense.CopyInto(part, licensePart3 + 1,
			licensePart4 - 1 - licensePart3);
		view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.link);
		view->InsertHyperText(part, new OpenFileAction(lgplPath.Path()));

		part.Truncate(0);
		haikuLicense.CopyInto(part, licensePart4 + 1,
			haikuLicense.Length() - 1 - licensePart4);
		view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
		view->Insert(part);
	} else {
		view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colors.text);
		view->Insert(haikuLicense);
	}

	InsertCopyrightEntries(view, colors);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
//
// licenses.txt names a licence by its SPDX name. Haiku's data/licenses
// folder names the same texts in its own way; these are the ones that
// differ. Any other name is the file name itself (distro/about/
// license-texts.tsv puts those files in data/licenses).
static const struct {
	const char* spdx;
	const char* file;
} kLicenseFiles[] = {
	{ "Apache-2.0", "Apache v2" },
	{ "BSD-2-Clause", "BSD (2-clause)" },
	{ "BSD-3-Clause", "BSD (3-clause)" },
	{ "GPL-2.0-only", "GNU GPL v2" },
	{ "GPL-2.0-or-later", "GNU GPL v2" },
	{ "GPL-3.0-only", "GNU GPL v3" },
	{ "GPL-3.0-or-later", "GNU GPL v3" },
	{ "LGPL-2.1-or-later", "GNU LGPL v2.1" },
	{ "MPL-2.0", "MPL v2.0" },
	{ "OFL-1.1", "SIL Open Font License v1.1" },
};


static void
AddLicenseLine(const BString& line, BString& body, BMessage& licenses,
	BMessage& sources, BString& url)
{
	if (line.StartsWith("License: ")) {
		BStringList names;
		BString(line.String() + 9).Split(", ", true, names);
		for (int32 i = 0; i < names.CountStrings(); i++) {
			BString license = names.StringAt(i).Trim();
			const char* file = license.String();
			for (size_t j = 0; j < B_COUNT_OF(kLicenseFiles); j++) {
				if (license == kLicenseFiles[j].spdx)
					file = kLicenseFiles[j].file;
			}
			// AddCopyrightEntry() shows the name and opens the file.
			BString named;
			named << license << " <" << file << ">";
			licenses.AddString("license", named);
		}
	} else if (line.StartsWith("Source code: "))
		sources.AddString("source", line.String() + 13);
	else if (line.StartsWith("Source: "))
		url = line.String() + 8;
	else if (line.Length() > 0) {
		if (body.Length() > 0)
			body << "\n";
		body << line;
	}
}


void
FillLicenses(HyperTextView* view, const TextColors& colors)
{
	if (view == NULL)
		return;

	// Every entry of distro/about/licenses.txt is drawn by
	// AddCopyrightEntry(), like Haiku's own entries below it, so the whole
	// page has one layout: the name, the text, the licences (each a link to
	// its text in data/licenses), the source code and the web site.
	BString text = LoadAboutResourceText("r5_licenses");
	BString name;
	BString body;
	BMessage licenses;
	BMessage sources;
	BString url;

	int32 start = 0;
	while (start <= text.Length()) {
		int32 end = text.FindFirst('\n', start);
		if (end < 0)
			end = text.Length();
		BString line;
		text.CopyInto(line, start, end - start);
		line.RemoveAll("\r");

		bool last = end >= text.Length();
		if (line.StartsWith("# ") || last) {
			if (!line.StartsWith("# "))
				AddLicenseLine(line, body, licenses, sources, url);
			if (name.Length() > 0) {
				AddCopyrightEntry(view, colors, name.String(), body.String(),
					StringVector(licenses, "license"),
					StringVector(sources, "source"),
					url.Length() > 0 ? url.String() : NULL);
			}
			name = line.StartsWith("# ") ? line.String() + 2 : "";
			body = "";
			licenses.MakeEmpty();
			sources.MakeEmpty();
			url = "";
		} else
			AddLicenseLine(line, body, licenses, sources, url);

		if (last)
			break;
		start = end + 1;
	}

	InsertCopyrightEntries(view, colors);
}
// SPDX-SnippetEnd


}	// namespace R5About
