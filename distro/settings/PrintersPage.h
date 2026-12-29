/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Printers page (issue #4725, generated/PRINTERS-DESIGN.md,
 * generated/PRINTERS-INVENTORY.md, docs/PRINTERS.md): the printer cards
 * (BCardStrip) with status and ink, the chosen printer with its print jobs
 * (Haiku's JobListView), and the account's own default printer, which this
 * page writes in the account's own settings. Adding, renaming, changing the
 * driver and removing need the lock; the rest is for everyone.
 */
#ifndef R5_SETTINGS_PRINTERS_PAGE_H
#define R5_SETTINGS_PRINTERS_PAGE_H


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
class JobListView;
class PageSpoolFolder;
class SettingsContext;

namespace BAppearanceKit {
	class BCardStrip;
}


// One printer folder, as the page shows it.
struct PrinterInfo {
								PrinterInfo();

			BString				name;
			BString				driver;
			BString				transport;
			BString				address;
			BString				state;
			BString				reasons;
			BMessage			ipp;
			bool				checked;
			bool				paused;
			bool				isDefault;
			int32				jobs;
			node_ref			node;
			// ipps:// only: the certificate print_server trusts, and a
			// changed one it refused (R5_PSRV_PRINTER_ATTR_CERT, _CERT_NEW).
			BString				certificate;
			BString				newCertificate;

			bool				IsPdf() const;
			// Its driver's output goes to a file ("Print To File").
			bool				IsToFile() const;
			BString				StatusText() const;
			// 0 fine, 1 attention (ink), 2 stopped (paper, jam, offline),
			// 3 unknown
			int32				StatusLevel() const;
			BString				Connection() const;
			BString				Model() const;
			// The printer's own web page: printer-more-info, else the
			// network address over http. Empty for others.
			BString				WebPage() const;
};


// "--add <transport> <port>" from a notification, or the dashed card.
const uint32 kMsgPrintersOpenAdd = 'prOA';
// "--printer <name>" from a notification.
const uint32 kMsgPrintersSelect = 'prSN';

// The account's own choice, in ~/config/settings/r5-settings/printers
// (SettingsContext::WriteSettings("printers")): "mode" is
// R5_PSRV_DEFAULT_FIXED or R5_PSRV_DEFAULT_LAST_USED, "printer" the fixed
// one. "last used" is written there by the account's own BPrintJob.
// print_server only reads that file.
#define R5_PRINTERS_SETTINGS_ID		"printers"


class PrintersPage : public BGroupView {
public:
								PrintersPage(SettingsContext* context);
	virtual						~PrintersPage();

	virtual	void				AttachedToWindow();
	virtual	void				AllAttached();
	virtual	void				DetachedFromWindow();
	virtual	void				MessageReceived(BMessage* message);

			status_t			Revert();
			status_t			ApplyDefaults();

			// For the page that replaces this one: the chosen printer and what
			// Revert puts back.
			void				SaveOpened(BMessage* state) const;
			void				RestoreOpened(const BMessage& state);

			// From the job folder of the chosen printer.
			void				JobsChanged();

private:
			void				_Reload();
			void				_ReadPrinters();
			void				_ReadMyDefault();
			BString				_Effective() const;
			void				_FillCards();
			void				_Watch();
			void				_ShowSelected();
			void				_ShowInk(const PrinterInfo* info);
			void				_ShowJobs();
			void				_UpdateDefaultRow();
			void				_SyncLock();
			bool				_Admin() const;
			PrinterInfo*		_Selected() const;
			status_t			_Send(BMessage& request, BMessage* reply = NULL);
			void				_SetMyDefault(const char* mode,
									const char* printer);
			void				_Remove(bool confirmed);
			void				_TrustCertificate();
			void				_Details();
			void				_Error(const char* what, status_t status);

			SettingsContext*	fContext;
			BObjectList<PrinterInfo, true>	fPrinters;
			BString				fSelectedName;

			BMessage			fChoice;
			BString				fMode;
			BString				fFixed;
			BString				fEffective;
			BMessage			fRevertChoice;
			bool				fHaveRevert;

			BAppearanceKit::BCardStrip*	fCards;
			BStringView*		fName;
			BView*				fStar;
			BStringView*		fModel;
			BButton*			fDetailsButton;
			BButton*			fWebPage;
			BButton*			fCancelAll;
			BButton*			fPause;
			BGroupView*			fInk;
			BGroupView*			fCertificateRow;
			BButton*			fTrust;
			JobListView*		fJobs;
			BScrollView*		fJobsScroll;
			PageSpoolFolder*	fSpool;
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
