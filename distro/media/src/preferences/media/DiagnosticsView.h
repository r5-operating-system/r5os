/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Media's Diagnostics page (issue #5680): whether the media server runs,
 * restarting it, a test tone, the dropouts the output counted since the
 * server started, and the output latency the mixer reports.
 */
#ifndef DIAGNOSTICS_VIEW_H
#define DIAGNOSTICS_VIEW_H


#include <MediaDefs.h>
#include <OS.h>

#include "MediaPage.h"


class BButton;
class BMessageRunner;
class BSoundPlayer;
class BStringView;


class DiagnosticsView : public MediaPage {
public:
								DiagnosticsView();
	virtual						~DiagnosticsView();

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

	virtual	void				Shown();
	virtual	void				Hidden();
	virtual	void				MediaServicesChanged(bool running);

private:
	static	status_t			_RestartThread(void* data);
	static	void				_ToneHook(void* cookie, void* buffer,
									size_t size,
									const media_raw_audio_format& format);

			void				_Refresh();
			void				_PlayTone();
			void				_StopTone();

			BStringView*		fState;
			BStringView*		fDropouts;
			BStringView*		fLatency;
			BStringView*		fToneNote;
			BButton*			fRestartButton;
			BButton*			fToneButton;

			BMessageRunner*		fRefreshRunner;
			BMessageRunner*		fStopRunner;
			BSoundPlayer*		fTonePlayer;
			int64				fToneFrame;
			thread_id			fRestartThread;
};


#endif	// DIAGNOSTICS_VIEW_H
