/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The windows of the Printers page: Add a printer (found printers first,
 * then by address), Rename and Change driver, and the test page.
 */
#ifndef R5_SETTINGS_PRINTERS_WINDOWS_H
#define R5_SETTINGS_PRINTERS_WINDOWS_H


#include <Messenger.h>
#include <ObjectList.h>
#include <String.h>
#include <StringList.h>
#include <Window.h>


class BButton;
class BControl;
class BView;
class BCheckBox;
class BGroupView;
class BMenuField;
class BPopUpMenu;
class BStringView;
class BTextControl;
struct PrinterInfo;


// To the page: "name" was added or renamed.
const uint32 kMsgPrinterAdded = 'prPA';
const uint32 kMsgPrinterRenamed = 'prPR';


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
	bool		unsupported;
};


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
	static	status_t			_SearchThread(void* data);
			void				_Search();
			void				_Rebuild();
			void				_Add(int32 index, const char* driver);
			void				_AddByHand();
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
			BGroupView*			fList;
			BStringView*		fSearching;
			BStringView*		fLockLine;
			BControl*			fFold;
			BView*				fByHand;
			BTextControl*		fAddress;
			BPopUpMenu*			fDriverMenu;
			BTextControl*		fName;
			BButton*			fHandAdd;
			thread_id			fThread;
	volatile bool				fQuit;
};


class RenamePrinterWindow : public BWindow {
public:
								RenamePrinterWindow(BWindow* parent,
									BMessenger page, const char* name);
	virtual	void				MessageReceived(BMessage* message);

private:
			BMessenger			fPage;
			BString				fOldName;
			BTextControl*		fName;
};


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


// The installed printer drivers (add-ons/Print), by name.
void			printer_drivers(BStringList& drivers);

// Prints R5's test page on \a printer.
void			print_test_page(const char* printer);


#endif	// R5_SETTINGS_PRINTERS_WINDOWS_H
