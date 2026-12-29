/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_SETUP_THEME_H
#define R5_SETUP_THEME_H


#include <stdint.h>


/*!	The look of R5 Setup's window, from the approved mockup
	(docs/design/windows-setup-mockup/windows-setup.html, owner 14 Dec 2026),
	which is the specification: the R5 light colours of
	docs/design/THEMING.md A1, square, the yellow tab. Sizes are in device
	independent pixels (96 per inch), as the mockup's CSS pixels.
*/
namespace theme {


// Colours as 0xRRGGBB.
static const uint32_t kPanel			= 0xeef1f5;
static const uint32_t kPanelBorder		= 0x9aa4b2;
static const uint32_t kCard				= 0xffffff;
static const uint32_t kCardBorder		= 0xd4dae3;
static const uint32_t kRule				= 0xe4e9f0;
static const uint32_t kText				= 0x141414;
static const uint32_t kBodyText			= 0x1e293b;
static const uint32_t kListText			= 0x334155;
static const uint32_t kSubText			= 0x475569;
static const uint32_t kSmallText		= 0x64748b;
static const uint32_t kStepsArrow		= 0x94a3b8;
static const uint32_t kControl			= 0xf7f8fa;
static const uint32_t kControlBorder	= 0xb4bcc8;
static const uint32_t kAccent			= 0x0084ff;
static const uint32_t kAccentBorder		= 0x0070da;
static const uint32_t kLink				= 0x0070da;
static const uint32_t kRed				= 0xd92d2d;
static const uint32_t kRedBorder		= 0xb71f1f;
static const uint32_t kTrack			= 0xd7dde6;
static const uint32_t kOk				= 0x22a35a;
static const uint32_t kWarn				= 0xe0a100;
static const uint32_t kWait				= 0x94a3b8;
static const uint32_t kTickBorder		= 0x8c96a5;
static const uint32_t kKnobBorder		= 0x6b7686;

static const uint32_t kNoteYellow		= 0xfff4d6;
static const uint32_t kNoteYellowBorder	= 0xf0d58a;
static const uint32_t kNoteYellowText	= 0x3d3000;
static const uint32_t kNoteRed			= 0xfde8e8;
static const uint32_t kNoteRedBorder	= 0xf3b4b4;
static const uint32_t kNoteRedText		= 0x5a0f0f;

static const uint32_t kDiskEfi			= 0xcfd6e0;
static const uint32_t kDiskWindows		= 0x3b82c4;
static const uint32_t kDiskR5			= 0xffcb00;
static const uint32_t kDiskRecovery		= 0xe6b800;

// The yellow tab, drawn as R5's window tab.
static const uint32_t kTab				= 0xffcb00;
static const uint32_t kTabBorder		= 0x8a7200;
static const uint32_t kTabClose			= 0xffe066;
static const float kTabHeight			= 22;
static const float kTabPadLeft			= 5;
static const float kTabPadRight			= 12;
static const float kTabGap				= 8;
static const float kTabCloseSize		= 12;
static const float kTabFontSize			= 12;

// The panel under the tab.
static const float kPanelWidth			= 800;
static const float kPanelHeight			= 580;
static const float kPad					= 28;
static const float kHeadTop				= 18;
static const float kPebble				= 64;
static const float kHeadGap				= 14;
static const float kKickerSize			= 12.5f;
static const float kTitleSize			= 22;
static const float kStepsSize			= 11.5f;
static const float kStepsBottom			= 12;
static const float kBodyTop				= 4;
static const float kBodyGap				= 12;
static const float kFootTop				= 14;
static const float kFootBottom			= 20;
static const float kButtonHeight		= 32;
static const float kButtonPad			= 16;
static const float kButtonGap			= 10;
static const float kButtonSize			= 13;

static const float kTextSize			= 13.5f;
static const float kTextLine			= 1.55f;
static const float kTextWidth			= 640;
static const float kSmallSize			= 11.5f;
static const float kSmallLine			= 1.45f;

// The installing screen's pebble.
static const float kBigPebble			= 128;

// R5's full window shadow, the "balanced" step of the compositor
// (distro/desktop/src/servers/app/WindowEffectLevels.h): softness 14, so a
// box blur of radius 5 three times, reaching 15 pixels; 4 pixels down; 34 %
// black at the edge.
static const int kShadowRadius			= 5;
static const int kShadowReach			= 15;
static const int kShadowOffset			= 4;
static const int kShadowStrength		= 34 * 255 / 100;


}	// namespace theme


#endif	// R5_SETUP_THEME_H
