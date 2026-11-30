/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Printers page (issue #4725, generated/PRINTERS-DESIGN.md,
 * docs/PRINTERS.md): the printer cards with status and ink, the chosen
 * printer with its print jobs, and the account's own default printer.
 * Adding, renaming, changing the driver and removing need the lock; the
 * rest is for everyone.
 */
#ifndef R5_SETTINGS_PRINTERS_PAGE_H
#define R5_SETTINGS_PRINTERS_PAGE_H


#include <Bitmap.h>
#include <GroupView.h>
#include <Message.h>
#include <Node.h>
#include <ObjectList.h>
#include <String.h>


class BButton;
class BMenuField;
class BMessageRunner;
class BPopUpMenu;
class BRadioButton;
class BScrollView;
class BStringView;
class SettingsContext;
class PrinterCards;
class InkView;


// One printer folder, as the page shows it.
struct PrinterInfo {
								PrinterInfo();
								~PrinterInfo();

			BString				name;
			BString				driver;
			BString				transport;
			BString				address;
			BString				state;
			BString				reasons;
			BMessage			ipp;
			bool				checked;
			bool				isDefault;
			int32				jobs;
			node_ref			node;
			BBitmap*			picture;

			bool				IsPdf() const;
			BString				StatusText() const;
			// 0 fine, 1 attention (ink), 2 stopped (paper, jam, offline),
			// 3 unknown
			int32				StatusLevel() const;
			BString				Connection() const;
			BString				Model() const;
};


// "--add <transport> <port>" from a notification, or the dashed card.
const uint32 kMsgPrintersOpenAdd = 'prOA';
// "--printer <name>" from a notification.
const uint32 kMsgPrintersSelect = 'prSN';


class PrintersPage : public BGroupView {
public:
								PrintersPage(SettingsContext* context);
	virtual						~PrintersPage();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				MessageReceived(BMessage* message);

			status_t			Revert();
			status_t			ApplyDefaults();

private:
			void				_Reload();
			void				_ReadPrinters();
			void				_ReadMyDefault();
			void				_Watch();
			void				_ShowSelected();
			void				_UpdateJobs();
			void				_UpdateDefaultRow();
			void				_SyncLock();
			bool				_Admin() const;
			PrinterInfo*		_Selected() const;
			status_t			_Send(BMessage& request, BMessage* reply = NULL);
			void				_SetMyDefault(const char* mode,
									const char* printer);
			void				_PrintTestPage();
			void				_Rename();
			void				_ChangeDriver();
			void				_Remove(bool confirmed);
			void				_Details();
			void				_Error(const char* what, status_t status);

			SettingsContext*	fContext;
			BObjectList<PrinterInfo, true>	fPrinters;
			BString				fSelectedName;

			BString				fMode;
			BString				fFixed;
			BString				fEffective;
			BString				fRevertMode;
			BString				fRevertFixed;
			bool				fHaveRevert;

			PrinterCards*		fCards;
			BStringView*		fLockLine;
			BView*				fDetails;
			BStringView*		fName;
			BStringView*		fStar;
			BStringView*		fModel;
			BButton*			fDetailsButton;
			InkView*			fInk;
			BView*				fJobs;
			BScrollView*		fJobsScroll;
			BButton*			fTestPage;
			BButton*			fRename;
			BButton*			fDriver;
			BButton*			fRemove;
			BRadioButton*		fAlwaysUse;
			BRadioButton*		fLastUsed;
			BPopUpMenu*			fDefaultMenu;
			BMenuField*			fDefaultField;
			BMessageRunner*		fWatchRunner;
};


#endif	// R5_SETTINGS_PRINTERS_PAGE_H
