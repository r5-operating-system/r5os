/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The windows of the Printers page (generated/PRINTERS-INVENTORY.md):
 * "Add a printer", "Change driver" and the test page.
 */
#ifndef R5_SETTINGS_PRINTERS_WINDOWS_H
#define R5_SETTINGS_PRINTERS_WINDOWS_H


#include <Looper.h>
#include <Messenger.h>
#include <ObjectList.h>
#include <String.h>
#include <StringList.h>
#include <Window.h>


class BBitmap;
class BButton;
class BControl;
class BGroupView;
class BMenuField;
class BMessageRunner;
class BPopUpMenu;
class BScrollView;
class BStringView;
class BTextControl;
class BarberPole;
struct PrinterInfo;


// To the page: "name" was added.
const uint32 kMsgPrinterAdded = 'prPA';


// One printer the search found.
struct FoundPrinter {
	BString		name;
	BString		detail;
	BString		transport;
	BString		port;
	BString		languages;
	BString		driver;
		// empty: it needs a driver chosen
	bool		added;
};


/*!	Looks for printers when asked (a BMessageRunner asks every 15 seconds
	while "Add a printer" is open): network printers through mDNS, USB
	printers from print_server. Its own looper, so the window never waits
	for the network.
*/
class PrinterSearcher : public BLooper {
public:
								PrinterSearcher(BMessenger window);
	virtual	void				MessageReceived(BMessage* message);

private:
			BMessenger			fWindow;
};


/*!	"Add a printer", as the mockup (generated/printers-mockup/add-light.png):
	a row per printer found, with its picture, name, one quiet line, the
	driver question only where one is needed, and a plain Add; then Haiku's
	disclosure triangle (Tracker's PaneSwitch) for adding by address.
*/
class AddPrinterWindow : public BWindow {
public:
								AddPrinterWindow(BWindow* parent,
									BMessenger page,
									BObjectList<PrinterInfo, true>* printers,
									bool admin, const char* transport,
									const char* port);
	virtual						~AddPrinterWindow();
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_Found(BMessage* message);
			void				_Rebuild();
			void				_Add(int32 index);
			void				_AddByHand();
			void				_ChooseConnection();
			status_t			_SendAdd(const char* name, const char* driver,
									const char* transport, const char* port);
			bool				_Known(const BString& transport,
									const BString& port) const;
			BString				_FreeName(const BString& wanted) const;

			BMessenger			fPage;
			BStringList			fNames;
			BStringList			fAddresses;
			bool				fAdmin;
			BObjectList<FoundPrinter, true>	fFound;
			BMessage			fLastFound;
			BMessage			fChosenDrivers;
				// port -> driver the person chose
			BGroupView*			fRows;
			BGroupView*			fListHolder;
			BarberPole*			fSearching;
			BControl*			fByHandSwitch;
			BView*				fByHand;
			BTextControl*		fAddress;
			BPopUpMenu*			fDriverMenu;
			BTextControl*		fName;
			BMenuItem*			fToFile;
			BButton*			fHandAdd;
			PrinterSearcher*	fSearcher;
			BMessageRunner*		fRunner;
};


/*!	Change driver…: one menu of the installed drivers, Cancel and Change,
	in the shape of the Rename window.
*/
class DriverWindow : public BWindow {
public:
								DriverWindow(BWindow* parent,
									BMessenger page, const char* name,
									const char* driver);
	virtual	void				MessageReceived(BMessage* message);

private:
			BMessenger			fPage;
			BString				fPrinter;
			BPopUpMenu*			fMenu;
};


// A list in a BScrollView inside holder (a BGroupView of its own), with a
// vertical scrollbar only when vertical is true: BScrollView keeps the room
// of a hidden scrollbar, so the scroll view is made again when that changes
// (owner: as few scrollbars as possible).
void			set_list_scroll_bar(BGroupView* holder, BView* target,
					bool vertical);

// The installed printer drivers (add-ons/Print), by name.
void			printer_drivers(BStringList& drivers);

// Prints Haiku's test page on that printer.
void			print_test_page(const char* name, const char* driver,
					const char* transport, const char* transportAddress);


#endif	// R5_SETTINGS_PRINTERS_WINDOWS_H
