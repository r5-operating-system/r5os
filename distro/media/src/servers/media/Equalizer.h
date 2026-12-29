/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_EQUALIZER_H
#define R5_EQUALIZER_H


#include <Locker.h>
#include <MediaNode.h>


class BMediaRoster;


static const int32 kEqualizerBands = 10;


/*!	The equalizer between the system mixer and the audio output: one setting
	for the computer, like the output itself (issue #5687). DefaultManager
	owns it. Its rescan thread is the only one that touches the nodes; the
	values may be set and read from any thread.
*/
class Equalizer {
public:
			struct Values {
				bool			on;
				bool			bypass;
				float			gain;
				float			bands[kEqualizerBands];
			};

								Equalizer();

			// before the add-ons are loaded
			void				Load();

			void				Set(const Values& values);
			// active: the sound goes through it. status: why not, when it
			// is on.
			void				Get(Values& values, bool& active,
									status_t& status);

	// The rescan thread only.

			// Brings the chain in line with the values. output and input are
			// mixer -> card, connected; they are the new ones after the EQ
			// was taken out. An error: the mixer is connected to nothing.
			status_t			Update(BMediaRoster* roster,
									media_output& output,
									media_input& input);
			// Takes the whole chain apart, before another output. False when
			// the EQ is not in it.
			bool				Disconnect(BMediaRoster* roster);
			void				Save();

private:
			status_t			_FindNode(BMediaRoster* roster,
									media_node* node);
			status_t			_Insert(BMediaRoster* roster,
									media_output& output,
									media_input& input);
			status_t			_Remove(BMediaRoster* roster,
									media_output& output,
									media_input& input);
			status_t			_ConnectDirect(BMediaRoster* roster,
									media_output& output,
									media_input& input);
			void				_Unlink(BMediaRoster* roster);
			void				_Apply(BMediaRoster* roster,
									const Values& values);
			void				_SetStatus(status_t status);

			BLocker				fLock;
			Values				fValues;
			bool				fChanged;
			bool				fActive;
			status_t			fStatus;

			media_node			fNode;
			media_output		fFromMixer;
			media_input			fToEqualizer;
			media_output		fFromEqualizer;
			media_input			fToCard;
};


#endif	// R5_EQUALIZER_H
