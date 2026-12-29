// SPDX-FileCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
//
// The R5Book frame: the top bar with search, the grouped contents on the left,
// and the footer, the same on every page. It also exports R5_SEARCH_INDEX for
// the top-bar search and class-index.html, and defines the line glyphs with
// the same geometry as distro/icons/R5Icons.cpp.
(function () {
	const here = location.pathname.split("/").pop() || "index.html";
	const page = document.body.dataset.page || "index";

	const groups = [
		{
			title: "Start here",
			nav: "start",
			pages: [
				{
					file: "index.html",
					label: "Introduction & Kit map",
					items: [
						["index.html#linking", "Linking a program"],
						["index.html#rules", "Rules for LibR5"],
					],
				},
			],
		},
		{
			title: "Kits",
			nav: "kits",
			pages: [
				{
					file: "admin-kit.html",
					label: "Admin Kit",
					items: [
						["admin-kit.html#why", "Why not ReturnAddress()"],
						["admin-kit.html#service", "Service side"],
						["admin-kit.html#client", "Client side"],
						["admin-kit.html#local", "Messages within one team"],
						["admin-kit.html#home-files", "Files in an account's home"],
						["admin-kit.html#names", "Account names"],
						["admin-kit.html#sessions", "Who is signed in"],
						["admin-kit.html#port-proxy", "Port proxy for a service"],
						["admin-kit.html#guard-alert", "Guarding an alert"],
						["admin-kit.html#become", "Giving up uid 0"],
						["admin-kit.html#trusted-add-ons", "Trusted add-ons"],
						["admin-kit.html#BAdminRequest", "BAdminRequest"],
						["admin-kit.html#efi-boot", "Firmware boot entry"],
						["admin-kit.html#which-system", "Which system is running"],
						["admin-kit.html#seat", "Seat devices"],
						["admin-kit.html#other-volume", "Another R5 on a volume"],
						["admin-kit.html#services", "Where it is used"],
					],
				},
				{
					file: "archive-kit.html",
					label: "Archive Kit",
					items: [
						["archive-kit.html#BArchive", "BArchive"],
						["archive-kit.html#BArchiveEntry", "BArchiveEntry"],
						["archive-kit.html#BArchiveWriter", "BArchiveWriter"],
						["archive-kit.html#BArchiveRoster", "BArchiveRoster"],
						["archive-kit.html#functions", "Functions"],
						["archive-kit.html#addons", "Format add-ons"],
						["archive-kit.html#example", "Example"],
					],
				},
				{
					file: "appearance-kit.html",
					label: "Appearance Kit",
					groupFiles: [
						"appearance-kit.html",
						"appearance-cards.html",
						"appearance-controls.html",
						"appearance-lists.html",
						"appearance-settings.html",
						"appearance-effects.html",
						"appearance-themes.html",
						"making-themes.html",
					],
					subpages: [
						{
							file: "appearance-cards.html",
							label: "Cards & layout",
							items: [
								["appearance-cards.html#BActionCard", "BActionCard"],
								["appearance-cards.html#BCard", "BCard"],
								["appearance-cards.html#BCardStrip", "BCardStrip"],
								["appearance-cards.html#BCardStripItem", "BCardStripItem"],
								["appearance-cards.html#BChoiceCard", "BChoiceCard"],
							],
						},
						{
							file: "appearance-controls.html",
							label: "Controls & views",
							items: [
								["appearance-controls.html#BAccentButton", "BAccentButton"],
								["appearance-controls.html#BAxisBar", "BAxisBar"],
								["appearance-controls.html#BColorDots", "BColorDots"],
								["appearance-controls.html#BColorPicker", "BColorPicker"],
								["appearance-controls.html#BFormatBar", "BFormatBar"],
								["appearance-controls.html#BIconView", "BIconView"],
								["appearance-controls.html#BFirstStartWindow", "BFirstStartWindow"],
								["appearance-controls.html#BNote", "BNote"],
								["appearance-controls.html#BPasswordControl", "BPasswordControl"],
								["appearance-controls.html#BPasswordStrengthBar", "BPasswordStrengthBar"],
								["appearance-controls.html#BRichTextView", "BRichTextView"],
								["appearance-controls.html#BScreenArrangement", "BScreenArrangement"],
								["appearance-controls.html#BSegmentedControl", "BSegmentedControl"],
								["appearance-controls.html#BTextField", "BTextField"],
								["appearance-controls.html#BToolButton", "BToolButton"],
								["appearance-controls.html#BTiltLevel", "BTiltLevel"],
							],
						},
						{
							file: "appearance-lists.html",
							label: "Lists & chrome",
							items: [
								["appearance-lists.html#BChromeMenuBar", "BChromeMenuBar"],
								["appearance-lists.html#BChromeView", "BChromeView"],
								["appearance-lists.html#BSourceListItem", "BSourceListItem"],
								["appearance-lists.html#BSourceListView", "BSourceListView"],
								["appearance-lists.html#BSummaryListItem", "BSummaryListItem"],
								["appearance-lists.html#BSummaryListView", "BSummaryListView"],
								["appearance-lists.html#BSummaryTitleView", "BSummaryTitleView"],
								["appearance-lists.html#BToolSeparator", "BToolSeparator"],
								["appearance-lists.html#set_chrome_glass", "set_chrome_glass()"],
							],
						},
						{
							file: "appearance-settings.html",
							label: "Settings & accounts",
							items: [
								["appearance-settings.html#BAboutPanel", "BAboutPanel"],
								["appearance-settings.html#BAdminLockBar", "BAdminLockBar"],
								["appearance-settings.html#BPageHeader", "BPageHeader"],
								["appearance-settings.html#BSettingsWindow", "BSettingsWindow"],
								["appearance-settings.html#BSidebar", "BSidebar"],
								["appearance-settings.html#BSidebarItem", "BSidebarItem"],
								["appearance-settings.html#BUserCard", "BUserCard"],
								["appearance-settings.html#BUserListItem", "BUserListItem"],
							],
						},
						{
							file: "appearance-effects.html",
							label: "Functions & effects",
							items: [
								["appearance-effects.html#functions", "Functions"],
								["appearance-effects.html#window-effects", "Window effects"],
								["appearance-effects.html#scaling", "Scaling"],
							],
						},
						{
							file: "appearance-themes.html",
							label: "Theming",
							items: [
								["appearance-themes.html#rules", "For developers"],
								["appearance-themes.html#r5modern", "R5 Modern controls"],
								["appearance-themes.html#dark", "Dark mode"],
								["appearance-themes.html#live", "Live switching"],
								["appearance-themes.html#api", "Themes.h"],
							],
						},
						{
							file: "making-themes.html",
							label: "Making themes",
							items: [
								["making-themes.html#file", "The theme file"],
								["making-themes.html#controls", "A control look"],
								["making-themes.html#scrollbars", "Scroll bar width"],
								["making-themes.html#decorator", "A decorator"],
								["making-themes.html#api", "The calls"],
								["making-themes.html#share", "Sharing a theme"],
							],
						},
					],
				},
				{
					file: "bluetooth-kit.html",
					label: "Bluetooth Kit",
					items: [
						["bluetooth-kit.html#view", "BluetoothView"],
						["bluetooth-kit.html#controller", "BluetoothController"],
						["bluetooth-kit.html#state", "BluetoothState"],
						["bluetooth-kit.html#switch", "The Bluetooth switch"],
						["bluetooth-kit.html#remote", "RemoteDevice"],
						["bluetooth-kit.html#hid", "Controllers, mice & keyboards"],
						["bluetooth-kit.html#le", "Low Energy devices"],
						["bluetooth-kit.html#le-l2cap", "sockaddr_l2cap_le"],
						["bluetooth-kit.html#audio", "Headphones and speakers"],
						["bluetooth-kit.html#settings", "Where users see it"],
					],
				},
				{
					file: "document-kit.html",
					label: "Document Kit",
					items: [
						["document-kit.html#BDocument", "BDocument"],
						["document-kit.html#BSection", "BSection"],
						["document-kit.html#BParagraph", "BParagraph"],
						["document-kit.html#BTextRun", "BTextRun"],
						["document-kit.html#BBlock", "BBlock"],
						["document-kit.html#BDocumentEdit", "BDocumentEdit"],
						["document-kit.html#BEditHistory", "BEditHistory"],
						["document-kit.html#format", "The base format"],
						["document-kit.html#example", "Example"],
					],
				},
				{
					file: "game-kit.html",
					label: "Game Kit",
					items: [
						["game-kit.html#controller", "BGameController"],
						["game-kit.html#example", "Example"],
						["game-kit.html#view", "BGameControllerView"],
						["game-kit.html#picture-bitmap", "PictureBitmap()"],
						["game-kit.html#feel", "Rumble, triggers & motion"],
						["game-kit.html#motion-view", "BGameControllerMotionView"],
						["game-kit.html#settings", "Where users see it"],
					],
				},
				{
					file: "graphics-kit.html",
					label: "Graphics Kit",
					items: [
						["graphics-kit.html#BVulkanView", "BVulkanView"],
						["graphics-kit.html#hooks", "The drawing thread"],
						["graphics-kit.html#example", "Example"],
						["graphics-kit.html#BGPUDevice", "BGPUDevice"],
						["graphics-kit.html#queues", "Queues"],
						["graphics-kit.html#features", "What is always there"],
						["graphics-kit.html#lost", "A lost device"],
					],
				},
				{
					file: "icons-kit.html",
					label: "Icons Kit",
					items: [
						["icons-kit.html#icon-bitmaps", "Icon bitmaps"],
						["icons-kit.html#icon-buttons", "Icon buttons"],
						["icons-kit.html#r5_icon_apply_overlay", "r5_icon_apply_overlay"],
						["icons-kit.html#r5_file_thumbnail_bitmap", "Thumbnails"],
						["icons-kit.html#r5_glyph", "r5_glyph"],
						["icons-kit.html#r5_level_glyph", "r5_level_glyph"],
						["icons-kit.html#r5_icon", "r5_icon"],
					],
				},
				{
					file: "midi2-kit.html",
					label: "MIDI 2 Kit",
					items: [
						["midi2-kit.html#sending", "BMidiLocalProducer"],
						["midi2-kit.html#ump", "The Universal MIDI Packet"],
						["midi2-kit.html#receiving", "BMidiLocalConsumer"],
						["midi2-kit.html#per-note", "Per-note controllers"],
						["midi2-kit.html#property-exchange", "Property Exchange"],
						["midi2-kit.html#profiles", "Profiles"],
						["midi2-kit.html#discovery", "Discovery"],
						["midi2-kit.html#identity", "Your program's identity"],
						["midi2-kit.html#usb", "USB MIDI 2.0 descriptors"],
						["midi2-kit.html#drivers", "For driver writers"],
					],
				},
				{
					file: "online-kit.html",
					label: "Online Kit",
					items: [
						["online-kit.html#BOnlineAccount", "BOnlineAccount"],
						["online-kit.html#BOnlineAccountRoster", "BOnlineAccountRoster"],
						["online-kit.html#watching", "Watching the list"],
						["online-kit.html#BSignInRequest", "BSignInRequest"],
						["online-kit.html#BServerSignInRequest", "BServerSignInRequest"],
						["online-kit.html#r5_online_get_password", "r5_online_get_password"],
						["online-kit.html#r5_online_get_access_token", "r5_online_get_access_token"],
						["online-kit.html#server-functions", "Functions for a server"],
						["online-kit.html#secrets", "Where the secrets are"],
						["online-kit.html#settings", "Where users see it"],
					],
				},
				{
					file: "power-kit.html",
					label: "Power Kit",
					items: [
						["power-kit.html#roster", "BPowerRoster"],
						["power-kit.html#watching", "Watching"],
						["power-kit.html#example", "Example"],
						["power-kit.html#brightness", "Brightness"],
						["power-kit.html#cases", "No battery, Safe mode, sleep"],
						["power-kit.html#settings", "Where users see it"],
					],
				},
				{
					file: "security-kit.html",
					label: "Security Kit",
					items: [
						["security-kit.html#BSecureBuffer", "BSecureBuffer"],
						["security-kit.html#BRandom", "BRandom"],
						["security-kit.html#BPasswordHash", "BPasswordHash"],
						["security-kit.html#BSealedData", "BSealedData"],
						["security-kit.html#ed25519", "Signatures"],
						["security-kit.html#crypt", "crypt() and Argon2id"],
						["security-kit.html#format", "R5SD wire format"],
						["security-kit.html#example", "Example"],
					],
				},
				{
					file: "spelling-kit.html",
					label: "Spelling Kit",
					items: [
						["spelling-kit.html#BSpellChecker", "BSpellChecker"],
						["spelling-kit.html#BHyphenator", "BHyphenator"],
						["spelling-kit.html#functions", "Functions"],
						["spelling-kit.html#data", "Dictionaries"],
						["spelling-kit.html#example", "Example"],
					],
				},
				{
					file: "storage-kit.html",
					label: "Storage Kit additions",
					items: [
						["storage-kit.html#documents", "Documents folder"],
						["storage-kit.html#old-home-path", "Paths from before the home move"],
						["storage-kit.html#BSystemCheck", "BSystemCheck"],
						["storage-kit.html#structs", "What a check returns"],
						["storage-kit.html#verdicts", "Verdicts and flags"],
						["storage-kit.html#functions", "Windows volumes"],
						["storage-kit.html#example", "Example"],
					],
				},
				{
					file: "update-kit.html",
					label: "Update Kit",
					items: [
						["update-kit.html#status", "Status"],
						["update-kit.html#check", "Check now"],
						["update-kit.html#boot-try", "The boot counter"],
						["update-kit.html#protocol", "Messages and files"],
					],
				},
				{
					file: "wifi-kit.html",
					label: "Wi-Fi Kit",
					items: [
						["wifi-kit.html#view", "WiFiView"],
						["wifi-kit.html#controller", "WiFiController"],
						["wifi-kit.html#state", "WiFiState"],
						["wifi-kit.html#glyphs", "Glyphs"],
						["wifi-kit.html#list", "Scan results"],
						["wifi-kit.html#roster", "BNetworkRoster"],
						["wifi-kit.html#link", "The link"],
						["wifi-kit.html#settings", "Where users see it"],
					],
				},
			],
		},
		{
			title: "Guides",
			nav: "guides",
			pages: [
				{
					file: "settings-modules.html",
					label: "Settings modules",
					items: [
						["settings-modules.html#files", "Where it goes"],
						["settings-modules.html#entry-points", "Entry points"],
						["settings-modules.html#SettingsModule", "SettingsModule"],
						["settings-modules.html#SettingsContext", "SettingsContext"],
						["settings-modules.html#storage", "Where the values go"],
						["settings-modules.html#admin", "The lock"],
						["settings-modules.html#translations", "Translating the page"],
						["settings-modules.html#example", "Example"],
						["settings-modules.html#limits", "Limits"],
					],
				},
				{
					file: "accounts.html",
					label: "Accounts & sessions",
					items: [
						["accounts.html#who", "Who your program runs as"],
						["accounts.html#paths", "Folders and settings"],
						["accounts.html#admin", "Administrator changes"],
						["accounts.html#session", "Lock and log out"],
						["accounts.html#first", "Try R5 and the first password"],
						["accounts.html#guest", "The guest and Shared"],
						["accounts.html#example", "Example: Sign in"],
					],
				},
				{
					file: "porting-multi-user.html",
					label: "Porting to multi-user R5",
					items: [
						["porting-multi-user.html#layout", "The home layout"],
						["porting-multi-user.html#standard", "What a standard account can do"],
						["porting-multi-user.html#private", "Settings are private"],
						["porting-multi-user.html#types", "File types and recent documents"],
						["porting-multi-user.html#refs", "References and queries"],
						["porting-multi-user.html#add-ons", "Add-ons and translators"],
						["porting-multi-user.html#services", "Servers and daemons"],
						["porting-multi-user.html#breaks", "What breaks in older programs"],
						["porting-multi-user.html#checklist", "Checklist"],
					],
				},
				{
					file: "security.html",
					label: "Security architecture",
					items: [
						["security.html#layers", "The layers"],
						["security.html#kernel", "Kernel"],
						["security.html#accounts", "Accounts"],
						["security.html#services", "System services"],
						["security.html#admin-kit", "Admin Kit"],
						["security.html#asking", "Asking for permission"],
						["security.html#desktops", "Desktops and sessions"],
						["security.html#developers", "For developers"],
						["security.html#limits", "Limits"],
					],
				},
				{
					file: "vulkan.html",
					label: "Vulkan in a window",
					items: [
						["vulkan.html#path", "How a frame reaches the screen"],
						["vulkan.html#surface", "vkCreateViewSurfaceRFIVE"],
						["vulkan.html#present", "vkQueuePresentKHR"],
						["vulkan.html#modes", "Present modes"],
						["vulkan.html#fallback", "GPU or software"],
						["vulkan.html#porting", "Porting a program"],
					],
				},
				{
					file: "web-content-view.html",
					label: "Web content view",
					items: [
						["web-content-view.html#overview", "Overview"],
						["web-content-view.html#methods", "Member functions"],
						["web-content-view.html#messages", "Reported messages"],
					],
				},
				{
					file: "servo-view.html",
					label: "A web page in a view",
					items: [
						["servo-view.html#start", "A page in a window"],
						["servo-view.html#rules", "One engine per program"],
						["servo-view.html#input", "Input and drawing"],
						["servo-view.html#questions", "Page questions"],
						["servo-view.html#limits", "Limits"],
					],
				},
				{
					file: "translations.html",
					label: "Translations",
					items: [
						["translations.html#code", "In the code"],
						["translations.html#catalog", "The catalog"],
						["translations.html#files", "The files"],
						["translations.html#weblate", "Weblate"],
						["translations.html#change", "Changing the English"],
						["translations.html#limits", "Limits"],
					],
				},
				{
					file: "guidelines.html",
					label: "Interface guidelines",
					items: [
						["guidelines.html#forms", "Forms"],
						["guidelines.html#cards", "Cards"],
						["guidelines.html#actions", "Buttons"],
						["guidelines.html#icons", "Icons"],
						["guidelines.html#settings", "Settings pages"],
						["guidelines.html#people", "Accounts"],
						["guidelines.html#words", "Words"],
					],
				},
			],
		},
		{
			title: "Drivers",
			nav: "guides",
			pages: [
				{
					file: "dma-for-drivers.html",
					label: "DMA for drivers",
					items: [
						["dma-for-drivers.html#overview", "Overview"],
						["dma-for-drivers.html#devices", "Devices"],
						["dma-for-drivers.html#mapping", "Mapping"],
						["dma-for-drivers.html#types", "Types and constants"],
						["dma-for-drivers.html#example", "Example"],
						["dma-for-drivers.html#dmaresource", "DMAResource and bus_dma"],
						["dma-for-drivers.html#iommu", "Turning the IOMMU on"],
						["dma-for-drivers.html#limits", "Limits"],
					],
				},
				{
					file: "user-buffers.html",
					label: "Buffers from programs",
					items: [
						["user-buffers.html#rules", "The rules"],
						["user-buffers.html#calls", "The calls"],
						["user-buffers.html#what-is-checked", "What the kernel checks"],
						["user-buffers.html#example", "Example"],
						["user-buffers.html#locks", "Copies and locks"],
					],
				},
			],
		},
		{
			title: "Reference",
			nav: "reference",
			pages: [
				{
					file: "haiku-additions.html",
					label: "Additions to Haiku kits",
					items: [
						["haiku-additions.html#BFormattingConventions", "BFormattingConventions"],
						["haiku-additions.html#BLocaleRoster", "BLocaleRoster"],
						["haiku-additions.html#BUSBEndpoint", "BUSBEndpoint"],
						["haiku-additions.html#decorator", "Decorator hooks"],
						["haiku-additions.html#wheel-phase", "input_wheel_phase"],
						["haiku-additions.html#usb-speed", "USB device speed"],
						["haiku-additions.html#efi", "EFI variables"],
						["haiku-additions.html#ports", "Ports"],
					],
				},
				{
					file: "debug-flags.html",
					label: "Debug flags",
					items: [
						["debug-flags.html#how", "How the files work"],
						["debug-flags.html#radeon_hd", "radeon_hd"],
						["debug-flags.html#kernel", "kernel"],
						["debug-flags.html#efi", "efi and safe mode"],
						["debug-flags.html#audio", "Audio"],
						["debug-flags.html#network", "Wi-Fi, Bluetooth, network"],
						["debug-flags.html#env", "Environment variables"],
					],
				},
				{
					file: "class-index.html",
					label: "Class & call index",
					items: [],
				},
			],
		},
	];

	// Search & Class Index entries (single source of truth, works from file://)
	window.R5_SEARCH_INDEX = [
		// Classes & types
		{ name: "BAccentButton", kind: "class", where: "Appearance: Controls", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-controls.html#BAccentButton", desc: "Accent-colored primary action button." },
		{ name: "BActionCard", kind: "class", where: "Appearance: Cards", header: "<Card.h>", lib: "libr5ui.so", href: "appearance-cards.html#BActionCard", desc: "Clickable card with title, subtitle, and tags." },
		{ name: "BAdminLockBar", kind: "class", where: "Appearance: Settings", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-settings.html#BAdminLockBar", desc: "Lock button paired with Revert and Defaults." },
		{ name: "BAxisBar", kind: "class", where: "Appearance: Controls", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-controls.html#BAxisBar", desc: "Live bar for a game controller axis or trigger." },
		{ name: "BCard", kind: "class", where: "Appearance: Cards", header: "<Card.h>", lib: "libr5ui.so", href: "appearance-cards.html#BCard", desc: "Framed card container for child views." },
		{ name: "BCardStrip", kind: "class", where: "Appearance: Cards", header: "<CardStrip.h>", lib: "libr5ui.so", href: "appearance-cards.html#BCardStrip", desc: "Horizontal row of selectable picture cards." },
		{ name: "BColorDots", kind: "class", where: "Appearance: Controls", header: "<ColorDots.h>", lib: "libr5ui.so", href: "appearance-controls.html#BColorDots", desc: "Row of round colour dots, one chosen." },
		{ name: "BAboutPanel", kind: "class", where: "Appearance: Settings", header: "<AboutPanel.h>", lib: "libr5ui.so", href: "appearance-settings.html#BAboutPanel", desc: "A program's About window in the look of About R5." },
		{ name: "BSettingsWindow", kind: "class", where: "Appearance: Settings", header: "<SettingsWindow.h>", lib: "libr5ui.so", href: "appearance-settings.html#BSettingsWindow", desc: "A program's own settings window in the frame of R5 Settings." },
		{ name: "BRichTextView", kind: "class", where: "Appearance: Controls", header: "<RichTextView.h>", lib: "libr5ui.so", href: "appearance-controls.html#BRichTextView", desc: "Formatted text to send as mail or chat: lists, links, highlight, HTML out." },
		{ name: "BFormatBar", kind: "class", where: "Appearance: Controls", header: "<FormatBar.h>", lib: "libr5ui.so", href: "appearance-controls.html#BFormatBar", desc: "The formatting row over a BRichTextView." },
		{ name: "BToolButton", kind: "class", where: "Appearance: Controls", header: "<ToolButton.h>", lib: "libr5ui.so", href: "appearance-controls.html#BToolButton", desc: "A flat toolbar button with a glyph, a short label, or a picture beside a label." },
		{ name: "BSourceListView", kind: "class", where: "Appearance: Lists & chrome", header: "<SourceListView.h>", lib: "libr5ui.so", href: "appearance-lists.html#BSourceListView", desc: "The column of sources: groups, rows with a count, headings." },
		{ name: "BSourceListItem", kind: "class", where: "Appearance: Lists & chrome", header: "<SourceListView.h>", lib: "libr5ui.so", href: "appearance-lists.html#BSourceListItem", desc: "One row, group or heading of a BSourceListView." },
		{ name: "BSummaryListView", kind: "class", where: "Appearance: Lists & chrome", header: "<SummaryListView.h>", lib: "libr5ui.so", href: "appearance-lists.html#BSummaryListView", desc: "A list of messages or chats, two lines or one a row, with buttons on hover." },
		{ name: "BSummaryListItem", kind: "class", where: "Appearance: Lists & chrome", header: "<SummaryListView.h>", lib: "libr5ui.so", href: "appearance-lists.html#BSummaryListItem", desc: "One message or chat of a BSummaryListView." },
		{ name: "BSummaryTitleView", kind: "class", where: "Appearance: Lists & chrome", header: "<SummaryListView.h>", lib: "libr5ui.so", href: "appearance-lists.html#BSummaryTitleView", desc: "Column titles above a BSummaryListView that sort." },
		{ name: "BChromeView", kind: "class", where: "Appearance: Lists & chrome", header: "<ChromeView.h>", lib: "libr5ui.so", href: "appearance-lists.html#BChromeView", desc: "A toolbar, side column or status line that can be glass, with a hairline edge." },
		{ name: "BChromeMenuBar", kind: "class", where: "Appearance: Lists & chrome", header: "<ChromeView.h>", lib: "libr5ui.so", href: "appearance-lists.html#BChromeMenuBar", desc: "A menu bar that draws only its titles on glass." },
		{ name: "BToolSeparator", kind: "class", where: "Appearance: Lists & chrome", header: "<ChromeView.h>", lib: "libr5ui.so", href: "appearance-lists.html#BToolSeparator", desc: "The upright line between groups of a toolbar." },
		{ name: "set_chrome_glass", kind: "function", where: "Appearance: Lists & chrome", header: "<ChromeView.h>", lib: "libr5ui.so", href: "appearance-lists.html#set_chrome_glass", desc: "Makes a view and every view under it glass." },
		{ name: "BSegmentedControl", kind: "class", where: "Appearance: Controls", header: "<SegmentedControl.h>", lib: "libr5ui.so", href: "appearance-controls.html#BSegmentedControl", desc: "Choices side by side in one well, one chosen." },
		{ name: "BDocument", kind: "class", where: "Document Kit", header: "<document/Document.h>", lib: "libr5doc.so", href: "document-kit.html#BDocument", desc: "A text document: sections, paragraphs, runs, the base format." },
		{ name: "BSection", kind: "class", where: "Document Kit", header: "<document/Section.h>", lib: "libr5doc.so", href: "document-kit.html#BSection", desc: "A page setup and its blocks." },
		{ name: "BParagraph", kind: "class", where: "Document Kit", header: "<document/Paragraph.h>", lib: "libr5doc.so", href: "document-kit.html#BParagraph", desc: "A paragraph: attributes, tab stops and runs." },
		{ name: "BTextRun", kind: "class", where: "Document Kit", header: "<document/TextRun.h>", lib: "libr5doc.so", href: "document-kit.html#BTextRun", desc: "A piece of text with one look." },
		{ name: "BBlock", kind: "class", where: "Document Kit", header: "<document/Block.h>", lib: "libr5doc.so", href: "document-kit.html#BBlock", desc: "One block of a section; unknown kinds are kept." },
		{ name: "BDocumentEdit", kind: "class", where: "Document Kit", header: "<document/DocumentEdit.h>", lib: "libr5doc.so", href: "document-kit.html#BDocumentEdit", desc: "One change of a document that can be undone." },
		{ name: "BEditHistory", kind: "class", where: "Document Kit", header: "<document/EditHistory.h>", lib: "libr5doc.so", href: "document-kit.html#BEditHistory", desc: "Undo and redo without a limit." },
		{ name: "R5_DOCUMENT_FORMAT", kind: "constant", where: "Document Kit", header: "<document/DocumentDefs.h>", lib: "libr5doc.so", href: "document-kit.html#format", desc: "The base format for documents in the Translation Kit." },
		{ name: "BColorPicker", kind: "class", where: "Appearance: Controls", header: "<ColorPicker.h>", lib: "libr5ui.so", href: "appearance-controls.html#BColorPicker", desc: "Colour field, hue bar, preview and Hex." },
		{ name: "BCardStripItem", kind: "class", where: "Appearance: Cards", header: "<CardStripItem.h>", lib: "libr5ui.so", href: "appearance-cards.html#BCardStripItem", desc: "One card item inside a BCardStrip." },
		{ name: "BChoiceCard", kind: "class", where: "Appearance: Cards", header: "<ChoiceCard.h>", lib: "libr5ui.so", href: "appearance-cards.html#BChoiceCard", desc: "One choice of several, like a radio button with a summary." },
		{ name: "BAccentButton::SetDestructive()", kind: "method", where: "Appearance: Controls", header: "<AccentButton.h>", lib: "libr5ui.so", href: "appearance-controls.html#BAccentButton", desc: "Makes the main button red for an action that cannot be undone." },
		{ name: "BNote::SetKind()", kind: "method", where: "Appearance: Controls", header: "<Note.h>", lib: "libr5ui.so", href: "appearance-controls.html#BNote", desc: "The red error note with Haiku's error icon." },
		{ name: "r5_admin_valid_login_name()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#names", desc: "The one rule for an account's login name." },
		{ name: "r5_admin_suggest_login_name()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#names", desc: "A login name made from a real name." },
		{ name: "r5_admin_valid_real_name()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#names", desc: "The one rule for an account's real name." },
		{ name: "r5_admin_check_login_name()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#names", desc: "The login-name rule with the reason a name is refused." },
		{ name: "BFormattingConventions::CoerceFormatForClock()", kind: "method", where: "Haiku kits", header: "<FormattingConventions.h>", lib: "libbe.so", href: "haiku-additions.html#BFormattingConventions", desc: "Adjusts a time pattern to 12- or 24-hour preference." },
		{ name: "BGPUDevice", kind: "class", where: "Graphics Kit", header: "<GPUDevice.h>", lib: "libr5graphics.so", href: "graphics-kit.html#BGPUDevice", desc: "The Vulkan device that all parts of a program share, with its queues and features." },
		{ name: "BGameController", kind: "class", where: "Game Kit", header: "<GameController.h>", lib: "libr5game.so", href: "game-kit.html#controller", desc: "Reads game controller buttons, axes, battery, and rumble." },
		{ name: "BGameControllerMotionView", kind: "class", where: "Game Kit", header: "<GameControllerMotionView.h>", lib: "libr5game.so", href: "game-kit.html#motion-view", desc: "Live view of controller gyro and accelerometer." },
		{ name: "BGameControllerView", kind: "class", where: "Game Kit", header: "<GameControllerView.h>", lib: "libr5game.so", href: "game-kit.html#view", desc: "Live picture of a game controller with pressed inputs." },
		{ name: "BGameControllerView::PictureBitmap()", kind: "method", where: "Game Kit", header: "<GameControllerView.h>", lib: "libr5game.so", href: "game-kit.html#picture-bitmap", desc: "Renders a controller outline bitmap at a chosen size." },
		{ name: "BHighScoreList", kind: "class", where: "Game Kit", header: "<HighScoreList.h>", lib: "libr5game.so", href: "game-kit.html#high-scores", desc: "BGameKit: the top 10 of one game variant, saved per person." },
		{ name: "BHighScoreView", kind: "class", where: "Game Kit", header: "<HighScoreView.h>", lib: "libr5game.so", href: "game-kit.html#high-scores", desc: "BGameKit: an arcade-style high score list with name entry." },
		{ name: "BPixelFont", kind: "class", where: "Game Kit", header: "<PixelFont.h>", lib: "libr5game.so", href: "game-kit.html#pixel-font", desc: "BGameKit: a 5 by 7 pixel font for scores and titles." },
		{ name: "BPartyEffect", kind: "class", where: "Game Kit", header: "<PartyEffect.h>", lib: "libr5game.so", href: "game-kit.html#party", desc: "BGameKit: fireworks and confetti for a win." },
		{ name: "BVulkanView", kind: "class", where: "Graphics Kit", header: "<VulkanView.h>", lib: "libr5graphics.so", href: "graphics-kit.html#BVulkanView", desc: "A view to draw in with Vulkan: device, swapchain, drawing thread and a new size." },
		{ name: "BWaveEffect", kind: "class", where: "Game Kit", header: "<WaveEffect.h>", lib: "libr5game.so", href: "game-kit.html#wave", desc: "BGameKit: a game's pieces fly away in an R5 wave after a win." },
		{ name: "BRumblePlayer", kind: "class", where: "Game Kit", header: "<RumblePlayer.h>", lib: "libr5game.so", href: "game-kit.html#rumble-player", desc: "BGameKit: plays rumble patterns on a controller from its own thread." },
		{ name: "format_game_time()", kind: "function", where: "Game Kit", header: "<GameTime.h>", lib: "libr5game.so", href: "game-kit.html#game-time", desc: "BGameKit: seconds as a clock shows them, 4:07." },
		{ name: "BIconView", kind: "class", where: "Appearance: Controls", header: "<R5IconView.h>", lib: "libr5ui.so", href: "appearance-controls.html#BIconView", desc: "Draws an icon bitmap pixel-for-pixel without stretching." },
		{ name: "BLocaleRoster::ApplySettings()", kind: "method", where: "Haiku kits", header: "<LocaleRoster.h>", lib: "libbe.so", href: "haiku-additions.html#BLocaleRoster", desc: "Applies changed locale settings immediately." },
		{ name: "BMidiLocalConsumer", kind: "class", where: "MIDI 2 Kit", header: "<MidiLocalConsumer.h>", lib: "libmidi2.so", href: "midi2-kit.html#receiving", desc: "Receives MIDI 1.0 or MIDI 2.0 UMP packets." },
		{ name: "BMidiLocalProducer", kind: "class", where: "MIDI 2 Kit", header: "<MidiLocalProducer.h>", lib: "libmidi2.so", href: "midi2-kit.html#sending", desc: "Sends MIDI 1.0 or MIDI 2.0 UMP packets." },
		{ name: "BNetworkRoster", kind: "addition", where: "Wi-Fi Kit", header: "<NetworkRoster.h>", lib: "libbnetapi.so", href: "wifi-kit.html#roster", desc: "R5 additions for Wi-Fi scan and connection details." },
		{ name: "BOnlineAccount", kind: "class", where: "Online Kit", header: "<OnlineAccounts.h>", lib: "libr5online.so", href: "online-kit.html#BOnlineAccount", desc: "One online account: provider, address, services and servers. Holds no password." },
		{ name: "BOnlineAccountRoster", kind: "class", where: "Online Kit", header: "<OnlineAccounts.h>", lib: "libr5online.so", href: "online-kit.html#BOnlineAccountRoster", desc: "The online accounts of this person: list, add, change, remove and watch." },
		{ name: "BPageHeader", kind: "class", where: "Appearance: Settings", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-settings.html#BPageHeader", desc: "Settings page title, subtitle, and icon header." },
		{ name: "BPasswordControl", kind: "class", where: "Appearance: Controls", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-controls.html#BPasswordControl", desc: "Password input field with show/hide eye glyph." },
		{ name: "BPasswordStrengthBar", kind: "class", where: "Appearance: Controls", header: "<PasswordControl.h>", lib: "libr5ui.so", href: "appearance-controls.html#BPasswordStrengthBar", desc: "Four-part strength hint under a new password." },
		{ name: "BPowerRoster", kind: "class", where: "Power Kit", header: "<PowerRoster.h>", lib: "libr5power.so", href: "power-kit.html#roster", desc: "Batteries, power source, processor profile, sleep, and power messages." },
		{ name: "BScreenArrangement", kind: "class", where: "Appearance: Controls", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-controls.html#BScreenArrangement", desc: "Interactive screen placement and selection view." },
		{ name: "BSidebar", kind: "class", where: "Appearance: Settings", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-settings.html#BSidebar", desc: "Category and page list for the Settings window." },
		{ name: "BSidebarItem", kind: "class", where: "Appearance: Settings", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-settings.html#BSidebarItem", desc: "One row inside a BSidebar." },
		{ name: "BServerSignInRequest", kind: "class", where: "Online Kit", header: "<OnlineAccounts.h>", lib: "libr5online.so", href: "online-kit.html#BServerSignInRequest", desc: "Signs in at a Mastodon server that the person chose." },
		{ name: "BSignInRequest", kind: "class", where: "Online Kit", header: "<OnlineAccounts.h>", lib: "libr5online.so", href: "online-kit.html#BSignInRequest", desc: "Signs in to Microsoft or Google in the browser, used like BAlert." },
		{ name: "BTiltLevel", kind: "class", where: "Appearance: Controls", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-controls.html#BTiltLevel", desc: "Two-axis bubble level indicator." },
		{ name: "BUSBEndpoint", kind: "addition", where: "Haiku kits", header: "<USBKit.h>", lib: "libdevice.so", href: "haiku-additions.html#BUSBEndpoint", desc: "Isochronous USB stream transfers." },
		{ name: "BUserCard", kind: "class", where: "Appearance: Settings", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-settings.html#BUserCard", desc: "Selectable account card with avatar, name, and role." },
		{ name: "BUserListItem", kind: "class", where: "Appearance: Settings", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-settings.html#BUserListItem", desc: "Account row for a BListView." },
		{ name: "B_USB_IOCTL_GET_DEVICE_SPEED", kind: "constant", where: "Haiku kits", header: "<USB3.h>", lib: "kernel / USB", href: "haiku-additions.html#usb-speed", desc: "Queries negotiated USB device speed." },
		{ name: "BluetoothController", kind: "class", where: "Bluetooth Kit", header: "<R5Bluetooth.h>", lib: "libr5bt.so", href: "bluetooth-kit.html#controller", desc: "Drives Bluetooth radio, discovery, pairing, and audio." },
		{ name: "BluetoothState", kind: "struct", where: "Bluetooth Kit", header: "<R5Bluetooth.h>", lib: "libr5bt.so", href: "bluetooth-kit.html#state", desc: "Snapshot of Bluetooth adapter and device state." },
		{ name: "BluetoothView", kind: "class", where: "Bluetooth Kit", header: "<R5Bluetooth.h>", lib: "libr5bt.so", href: "bluetooth-kit.html#view", desc: "Embeddable Bluetooth settings and device panel." },
		{ name: "Decorator hooks", kind: "abi", where: "Haiku kits", header: "<Decorator.h>", lib: "app_server", href: "haiku-additions.html#decorator", desc: "R5 decorator ABI version and window hooks." },
		{ name: "RemoteDevice", kind: "addition", where: "Bluetooth Kit", header: "<bluetooth/RemoteDevice.h>", lib: "libbluetooth.so", href: "bluetooth-kit.html#remote", desc: "R5 additions on Haiku's Bluetooth RemoteDevice." },
		{ name: "SettingsContext", kind: "struct", where: "Settings modules", header: "<SettingsModule.h>", lib: "Settings add-on", href: "settings-modules.html#SettingsContext", desc: "Host callbacks passed to a SettingsModule." },
		{ name: "SettingsModule", kind: "class", where: "Settings modules", header: "<SettingsModule.h>", lib: "Settings add-on", href: "settings-modules.html#SettingsModule", desc: "Interface implemented by a Settings page add-on." },
		{ name: "WiFiController", kind: "class", where: "Wi-Fi Kit", header: "<R5WiFi.h>", lib: "libr5wifi.so", href: "wifi-kit.html#controller", desc: "Drives Wi-Fi scanning, joining, and link state." },
		{ name: "WiFiState", kind: "struct", where: "Wi-Fi Kit", header: "<R5WiFi.h>", lib: "libr5wifi.so", href: "wifi-kit.html#state", desc: "Snapshot of Wi-Fi interface, scan list, and link." },
		{ name: "WiFiView", kind: "class", where: "Wi-Fi Kit", header: "<R5WiFiView.h>", lib: "libr5wifi.so", href: "wifi-kit.html#view", desc: "Embeddable Wi-Fi settings panel." },
		{ name: "efi_module_info", kind: "struct", where: "Haiku kits", header: "<EFI.h>", lib: "kernel / generic/efi/v1", href: "haiku-additions.html#efi", desc: "Reads UEFI variables from a kernel driver." },
		{ name: "input_wheel_phase", kind: "enum", where: "Haiku kits", header: "<InterfaceDefs.h>", lib: "libbe.so", href: "haiku-additions.html#wheel-phase", desc: "Touchpad scroll gesture phase on wheel messages." },
		{ name: "r5_admin_is_system_guest()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#service", desc: "True for the guest account R5 made itself." },
		{ name: "r5_is_live_medium()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#which-system", desc: "True when R5 runs from the installation medium (Try R5)." },
		{ name: "r5_is_recovery_system()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#which-system", desc: "True when this is the recovery system." },
		{ name: "r5_admin_assign_seat_devices()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#seat", desc: "Gives disc drives, joysticks and the screen to the account on screen." },
		{ name: "r5_admin_volume_administrators()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#other-volume", desc: "The administrators of the R5 on another volume." },
		{ name: "r5_admin_verify_volume_password()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#other-volume", desc: "Checks a password against the R5 on another volume." },
		{ name: "r5_efi_add_boot_entry()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#efi-boot", desc: "Puts R5 first in the firmware start menu." },
		{ name: "r5_efi_set_boot_next()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#efi-boot", desc: "Starts a firmware entry once at the next start." },
		{ name: "r5_efi_add_extra_boot_entry()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#efi-boot", desc: "Adds a second firmware entry that does not go first." },
		{ name: "r5_online_get_access_token()", kind: "function", where: "Online Kit", header: "<OnlineAccounts.h>", lib: "libr5online.so", href: "online-kit.html#r5_online_get_access_token", desc: "A valid token for an account that signed in through the browser." },
		{ name: "r5_online_get_server_token()", kind: "function", where: "Online Kit", header: "<OnlineAccounts.h>", lib: "libr5online.so", href: "online-kit.html#server-functions", desc: "The token of an account at a server the person chose, and where it may go." },
		{ name: "r5_online_server_name()", kind: "function", where: "Online Kit", header: "<OnlineAccounts.h>", lib: "libr5online.so", href: "online-kit.html#server-functions", desc: "The name of a server out of what a person typed." },
		{ name: "r5_online_sign_out()", kind: "function", where: "Online Kit", header: "<OnlineAccounts.h>", lib: "libr5online.so", href: "online-kit.html#server-functions", desc: "Removes an online account and ends its token at the server." },
		{ name: "r5_online_get_password()", kind: "function", where: "Online Kit", header: "<OnlineAccounts.h>", lib: "libr5online.so", href: "online-kit.html#r5_online_get_password", desc: "The password of an online account, from the key store." },
		{ name: "r5_find_documents_directory()", kind: "function", where: "Storage Kit", header: "<R5Storage.h>", lib: "libr5storage.so", href: "storage-kit.html#documents", desc: "The Documents folder in an account's home." },
		{ name: "r5_update_old_home_path()", kind: "function", where: "Storage Kit", header: "<R5Storage.h>", lib: "libr5storage.so", href: "storage-kit.html#old-home-path", desc: "Moves a stored /boot/home path into the account's new home." },
		{ name: "BSystemCheck", kind: "class", where: "Storage Kit", header: "<R5Storage.h>", lib: "libr5storage.so", href: "storage-kit.html#BSystemCheck", desc: "The other systems on a disk, and whether R5 fits next to them." },
		{ name: "system_check_room", kind: "struct", where: "Storage Kit", header: "<R5Storage.h>", lib: "libr5storage.so", href: "storage-kit.html#structs", desc: "One place R5 can take room from." },
		{ name: "system_check_verdict", kind: "enum", where: "Storage Kit", header: "<R5Storage.h>", lib: "libr5storage.so", href: "storage-kit.html#verdicts", desc: "Why R5 may or may not go next to another system." },
		{ name: "r5_is_windows_volume()", kind: "function", where: "Storage Kit", header: "<R5Storage.h>", lib: "libr5storage.so", href: "storage-kit.html#functions", desc: "True when a volume belongs to Windows." },
		{ name: "r5_get_esp_system_folders()", kind: "function", where: "Storage Kit", header: "<R5Storage.h>", lib: "libr5storage.so", href: "storage-kit.html#functions", desc: "The start folders of other systems on the EFI partition." },
		{ name: "r5_update_get_status()", kind: "function", where: "Update Kit", header: "<R5Update.h>", lib: "libr5update.so", href: "update-kit.html#status", desc: "What the update service is doing." },
		{ name: "r5_update_check_now()", kind: "function", where: "Update Kit", header: "<R5Update.h>", lib: "libr5update.so", href: "update-kit.html#check", desc: "Asks the update service to look for an update now." },
		{ name: "r5_update_get_boot_try()", kind: "function", where: "Update Kit", header: "<R5Update.h>", lib: "libr5update.so", href: "update-kit.html#boot-try", desc: "Reads the boot counter." },
		{ name: "r5_update_arm_boot_try()", kind: "function", where: "Update Kit", header: "<R5Update.h>", lib: "libr5update.so", href: "update-kit.html#boot-try", desc: "Arms a trial start of a new build." },
		{ name: "r5_update_confirm_boot_try()", kind: "function", where: "Update Kit", header: "<R5Update.h>", lib: "libr5update.so", href: "update-kit.html#boot-try", desc: "Confirms that a start reached Sign in." },
		{ name: "r5_security_ed25519_verify()", kind: "function", where: "Security Kit", header: "<R5Security.h>", lib: "libr5security.so", href: "security-kit.html#ed25519", desc: "Checks an Ed25519 signature." },
		{ name: "r5_security_ed25519_sign()", kind: "function", where: "Security Kit", header: "<R5Security.h>", lib: "libr5security.so", href: "security-kit.html#ed25519", desc: "Makes an Ed25519 signature." },
		{ name: "r5_security_ed25519_key_pair()", kind: "function", where: "Security Kit", header: "<R5Security.h>", lib: "libr5security.so", href: "security-kit.html#ed25519", desc: "Makes a new Ed25519 key pair." },
		{ name: "r5_bitmap_has_visible_pixel()", kind: "function", where: "Icons Kit", header: "<R5Icons.h>", lib: "libr5icons.so", href: "icons-kit.html#r5_file_thumbnail_bitmap", desc: "False for a picture that would draw as nothing." },
		{ name: "r5_replace_file_typed()", kind: "function", where: "Appearance: Functions", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-effects.html#functions", desc: "Writes a whole file and its file type in one step." },
		{ name: "r5_screen_scale()", kind: "function", where: "Appearance: Scaling", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-effects.html#scaling", desc: "How large a screen is drawn now, 1.0 to 3.0." },
		{ name: "r5_window_scale()", kind: "function", where: "Appearance: Scaling", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-effects.html#scaling", desc: "The scale of the screen a window is on." },
		{ name: "r5_screen_recommended_scale()", kind: "function", where: "Appearance: Scaling", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-effects.html#scaling", desc: "The scale R5 recommends for the screen." },
		{ name: "r5_screen_scale_steps()", kind: "function", where: "Appearance: Scaling", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-effects.html#scaling", desc: "The scales the screen has room for." },
		{ name: "r5_screen_chosen_scale()", kind: "function", where: "Appearance: Scaling", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-effects.html#scaling", desc: "The scale the person chose, 0 without a choice." },
		{ name: "r5_set_screen_scale()", kind: "function", where: "Appearance: Scaling", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-effects.html#scaling", desc: "Chooses the scale; for Settings." },
		{ name: "Port rights", kind: "rule", where: "Haiku kits", header: "<OS.h>", lib: "kernel", href: "haiku-additions.html#ports", desc: "Who may read, close or delete a port." },
		{ name: "is_user_address_range()", kind: "function", where: "Drivers", header: "<kernel.h>", lib: "kernel", href: "user-buffers.html#calls", desc: "True when a whole range lies in user memory." },
		{ name: "r5_is_external_disk()", kind: "function", where: "Storage Kit", header: "<R5Storage.h>", lib: "libr5storage.so", href: "storage-kit.html#functions", desc: "True for a disk plugged in from outside (USB, card reader)." },
		{ name: "r5_security_crypt()", kind: "function", where: "Security Kit", header: "<R5Security.h>", lib: "libr5security.so", href: "security-kit.html#crypt", desc: "Argon2id back end of libroot crypt()." },
		{ name: "r5_admin_send()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#client", desc: "Sends a privileged request to a service admin port." },
		{ name: "BAdminRequest", kind: "class", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#BAdminRequest", desc: "Asks the user at the screen for an administrator's Yes." },
		{ name: "BFirstStartWindow", kind: "class", where: "Appearance: Controls", header: "<FirstStartWindow.h>", lib: "libr5ui.so", href: "appearance-controls.html#BFirstStartWindow", desc: "The window of a program that needs something before it can start." },
		{ name: "BNote", kind: "class", where: "Appearance: Controls", header: "<Note.h>", lib: "libr5ui.so", href: "appearance-controls.html#BNote", desc: "A short remark in a rounded box under a form." },
		{ name: "BTextField", kind: "class", where: "Appearance: Controls", header: "<TextField.h>", lib: "libr5ui.so", href: "appearance-controls.html#BTextField", desc: "One-line text field with the frame of the password field." },
		{ name: "r5_admin_is_local()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#local", desc: "True when a message was marked by this team." },
		{ name: "r5_admin_mark_local()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#local", desc: "Marks a message that a team posts to itself." },
		{ name: "r5_admin_new_input_filter()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#service", desc: "Filter that accepts only real clicks and key presses." },
		{ name: "r5_admin_open_nofollow()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#home-files", desc: "Opens a file in a home without following a link." },
		{ name: "r5_admin_sender_elevated()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#service", desc: "True when the sender may change the computer now." },
		{ name: "r5_admin_active_session()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#sessions", desc: "The account whose desktop is shown." },
		{ name: "r5_admin_in_admin_group()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#sessions", desc: "True for a member of group admin." },
		{ name: "r5_admin_replace_file()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#replace-file", desc: "Replaces a whole file in one step, with mode and owner." },
		{ name: "r5_admin_signed_in_sessions()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#sessions", desc: "Everyone who is signed in." },
		{ name: "r5_admin_set_owner()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#home-files", desc: "Sets owner and mode on an open file." },
		{ name: "r5_admin_verify_password()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#service", desc: "Checks an account's password." },
		{ name: "r5_admin_read_home_file()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#home-files", desc: "Reads a file in an account's home without following a link." },
		{ name: "r5_admin_replace_home_file()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#home-files", desc: "Replaces a file in an account's home in one step, without following a link." },
		{ name: "r5_admin_proxy_start()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#port-proxy", desc: "Puts the kernel's sender into every message on a service's public port." },
		{ name: "r5_admin_proxy_sender()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#port-proxy", desc: "The sender of a message that came through the port proxy." },
		{ name: "r5_admin_proxy_add_route()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#port-proxy", desc: "Sends one handler's messages from the proxy to another port." },
		{ name: "r5_admin_proxy_stop()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#port-proxy", desc: "Stops a port proxy and deletes its public port." },
		{ name: "r5_admin_guard_alert()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#guard-alert", desc: "Lets only the user at the screen answer a root service's alert." },
		{ name: "r5_admin_become()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#become", desc: "A uid 0 helper gives up uid 0 for good." },
		{ name: "r5_add_on_path_is_trusted()", kind: "function", where: "Admin Kit", header: "<R5Admin.h>", lib: "libr5admin.so", href: "admin-kit.html#trusted-add-ons", desc: "True when a uid 0 team may load the code at a path." },
		{ name: "r5_draw_bitmap_1to1()", kind: "function", where: "Appearance: Functions", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-effects.html#functions", desc: "Draws a bitmap at its exact pixel size." },
		{ name: "r5_icon_apply_overlay()", kind: "function", where: "Icons Kit", header: "<R5Icons.h>", lib: "libr5icons.so", href: "icons-kit.html#r5_icon_apply_overlay", desc: "Lays a small icon over the corner of another." },
		{ name: "r5_replace_file()", kind: "function", where: "Appearance: Functions", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-effects.html#functions", desc: "Writes a whole file by a temporary file and a rename." },
		{ name: "r5_show_shutdown_warning()", kind: "function", where: "Appearance: Settings", header: "<AdminLock.h>", lib: "libr5ui.so", href: "appearance-settings.html#BAdminLockBar", desc: "Warns before a shut down while others are signed in." },
		{ name: "r5_avatar_draw()", kind: "function", where: "Appearance: Functions", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-effects.html#functions", desc: "Draws a circular user avatar badge." },
		{ name: "r5_button_set_icon()", kind: "function", where: "Icons Kit", header: "<R5Icons.h>", lib: "libr5icons.so", href: "icons-kit.html#icon-buttons", desc: "Sizes and sets an icon on a BButton." },
		{ name: "r5_button_set_lock()", kind: "function", where: "Icons Kit", header: "<R5Icons.h>", lib: "libr5icons.so", href: "icons-kit.html#icon-buttons", desc: "Sets the Settings administrator lock icon on a BButton." },
		{ name: "r5_file_set_thumbnail()", kind: "function", where: "Icons Kit", header: "<R5Icons.h>", lib: "libr5icons.so", href: "icons-kit.html#r5_file_thumbnail_bitmap", desc: "Stores the thumbnail of a file for every program." },
		{ name: "r5_file_thumbnail_bitmap()", kind: "function", where: "Icons Kit", header: "<R5Icons.h>", lib: "libr5icons.so", href: "icons-kit.html#r5_file_thumbnail_bitmap", desc: "The stored thumbnail of a file, or NULL when there is none." },
		{ name: "r5_media_length_string()", kind: "function", where: "Icons Kit", header: "<R5Icons.h>", lib: "libr5icons.so", href: "icons-kit.html#r5_file_thumbnail_bitmap", desc: "A song or film length as M:SS or H:MM:SS." },
		{ name: "r5_thumbnail_cache_directory()", kind: "function", where: "Icons Kit", header: "<R5Icons.h>", lib: "libr5icons.so", href: "icons-kit.html#r5_file_thumbnail_bitmap", desc: "The folder of the thumbnail cache." },
		{ name: "r5_translator_write_bitmap()", kind: "function", where: "Icons Kit", header: "<R5Icons.h>", lib: "libr5icons.so", href: "icons-kit.html#r5_file_thumbnail_bitmap", desc: "Writes a picture from a translator as a translator bitmap." },
		{ name: "r5_glyph", kind: "enum", where: "Icons Kit", header: "<R5Icons.h>", lib: "libr5icons.so", href: "icons-kit.html#r5_glyph", desc: "Monochrome line glyphs (power, restart, eye, Bluetooth)." },
		{ name: "r5_icon", kind: "enum", where: "Icons Kit", header: "<R5Icons.h>", lib: "libr5icons.so", href: "icons-kit.html#r5_icon", desc: "Predefined icon IDs (Back, Forward, Up, Home, Lock)." },
		{ name: "r5_icon_bitmap()", kind: "function", where: "Icons Kit", header: "<R5Icons.h>", lib: "libr5icons.so", href: "icons-kit.html#icon-bitmaps", desc: "Renders a predefined, HVIF, file, or MIME icon bitmap." },
		{ name: "r5_level_glyph", kind: "enum", where: "Icons Kit", header: "<R5Icons.h>", lib: "libr5icons.so", href: "icons-kit.html#r5_level_glyph", desc: "Multi-level line glyphs (battery, volume, signal)." },
		{ name: "r5_screen_draw()", kind: "function", where: "Appearance: Functions", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-effects.html#functions", desc: "Draws a monitor screen preview with Deskbar." },
		{ name: "r5_screen_work_area()", kind: "function", where: "Appearance: Functions", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-effects.html#functions", desc: "Gives a screen without the strip along the Deskbar's edge." },
		{ name: "r5_settings_apply_prefs_overlay()", kind: "function", where: "Appearance: Functions", header: "<R5UI.h>", lib: "libr5ui.so", href: "appearance-effects.html#functions", desc: "Applies the Settings wrench overlay to a bitmap." },
		{ name: "r5_settings_open_page()", kind: "function", where: "Settings modules", header: "<R5UI.h>", lib: "libr5ui.so", href: "settings-modules.html#open-page", desc: "Opens Settings on one page, also when it already runs." },
		{ name: "sockaddr_l2cap_le", kind: "struct", where: "Bluetooth Kit", header: "<R5Bluetooth.h>", lib: "libr5bt.so", href: "bluetooth-kit.html#le-l2cap", desc: "Socket address for Bluetooth Low Energy L2CAP." },
		{ name: "vkCreateViewSurfaceRFIVE()", kind: "function", where: "Vulkan", header: "<vulkan/vulkan_r5.h>", lib: "vulkan", href: "vulkan.html#surface", desc: "Creates a VkSurfaceKHR for a Haiku BView." },
		{ name: "set_theme()", kind: "function", where: "Appearance: Theming", header: "<Themes.h>", lib: "libr5ui.so", href: "appearance-themes.html#api", desc: "Applies the parts of a theme at once, live." },
		{ name: "theme_info", kind: "struct", where: "Appearance: Theming", header: "<Themes.h>", lib: "libr5ui.so", href: "appearance-themes.html#api", desc: "A saved combination of decorator, controls, Deskbar, mode and effects." },
		{ name: "B_THEME_CHANGED", kind: "constant", where: "Appearance: Making themes", header: "<Themes.h>", lib: "libr5ui.so", href: "making-themes.html#api", desc: "Sent to every program after a theme change." },
		{ name: "Making themes", kind: "guide", where: "Appearance: Making themes", header: "<Themes.h>", lib: "libr5ui.so", href: "making-themes.html", desc: "Theme files, a control look add-on, the scroll bar width, sharing." },
		{ name: "Theming", kind: "guide", where: "Appearance: Theming", header: "<Themes.h>", lib: "libr5ui.so", href: "appearance-themes.html#rules", desc: "Draw with be_control_look and ui_color so every theme works." },
		{ name: "Window effects", kind: "guide", where: "Appearance: Effects", header: "<Window.h>", lib: "app_server", href: "appearance-effects.html#window-effects", desc: "Alpha-ready drawing and glass window hints." },
		// Archive Kit
		{ name: "BArchive", kind: "class", where: "Archive Kit", header: "<R5Archive.h>", lib: "libr5archive.so", href: "archive-kit.html#BArchive", desc: "Opens a zip or other archive and walks its entries." },
		{ name: "BArchiveEntry", kind: "class", where: "Archive Kit", header: "<R5Archive.h>", lib: "libr5archive.so", href: "archive-kit.html#BArchiveEntry", desc: "One file, folder or link in an archive, and its data." },
		{ name: "BArchiveWriter", kind: "class", where: "Archive Kit", header: "<R5Archive.h>", lib: "libr5archive.so", href: "archive-kit.html#BArchiveWriter", desc: "Makes an archive from files, folders and data." },
		{ name: "BArchiveRoster", kind: "class", where: "Archive Kit", header: "<R5Archive.h>", lib: "libr5archive.so", href: "archive-kit.html#BArchiveRoster", desc: "The installed archive formats and the choices of Settings, Archives." },
		{ name: "r5_archive_mount()", kind: "function", where: "Archive Kit", header: "<R5Archive.h>", lib: "libr5archive.so", href: "archive-kit.html#functions", desc: "Opens an archive as a read-only folder." },
		// Security Kit
		{ name: "BSecureBuffer::WipeMessageField()", kind: "method", where: "Security Kit", header: "<R5Security.h>", lib: "libr5security.so", href: "security-kit.html#BSecureBuffer", desc: "Wipes a BMessage field in place, then removes it." },
		{ name: "BSecureBuffer", kind: "class", where: "Security Kit", header: "<R5Security.h>", lib: "libr5security.so", href: "security-kit.html#BSecureBuffer", desc: "Non-copyable byte buffer for secrets, wiped on clear and destruction." },
		{ name: "BRandom", kind: "class", where: "Security Kit", header: "<R5Security.h>", lib: "libr5security.so", href: "security-kit.html#BRandom", desc: "Cryptographically strong random bytes from /dev/urandom." },
		{ name: "BPasswordHash", kind: "class", where: "Security Kit", header: "<R5Security.h>", lib: "libr5security.so", href: "security-kit.html#BPasswordHash", desc: "Argon2id key derivation and PHC password hashing/verification." },
		{ name: "BSealedData", kind: "class", where: "Security Kit", header: "<R5Security.h>", lib: "libr5security.so", href: "security-kit.html#BSealedData", desc: "Authenticated encryption (XChaCha20-Poly1305) for buffers and files." },
		{ name: "BSpellChecker", kind: "class", where: "Spelling Kit", header: "<R5Spelling.h>", lib: "libr5spell.so", href: "spelling-kit.html#BSpellChecker", desc: "Checks words against a dictionary and suggests corrections." },
		{ name: "BHyphenator", kind: "class", where: "Spelling Kit", header: "<R5Spelling.h>", lib: "libr5spell.so", href: "spelling-kit.html#BHyphenator", desc: "Finds where a word may be hyphenated." },
		// Drivers
		{ name: "DMA for drivers", kind: "guide", where: "Drivers", header: "<DMA.h>", lib: "generic/dma/v1", href: "dma-for-drivers.html", desc: "The address to give a device, with or without an IOMMU." },
		{ name: "dma_module_info", kind: "struct", where: "Drivers", header: "<DMA.h>", lib: "generic/dma/v1", href: "dma-for-drivers.html#overview", desc: "The DMA mapping module: devices, map_buffer(), map_physical()." },
		{ name: "map_buffer()", kind: "function", where: "Drivers", header: "<DMA.h>", lib: "generic/dma/v1", href: "dma-for-drivers.html#mapping", desc: "get_memory_map_etc() for a device." },
		{ name: "map_physical()", kind: "function", where: "Drivers", header: "<DMA.h>", lib: "generic/dma/v1", href: "dma-for-drivers.html#mapping", desc: "The device address for a physical range." },
		{ name: "dma_segment", kind: "struct", where: "Drivers", header: "<DMA.h>", lib: "generic/dma/v1", href: "dma-for-drivers.html#types", desc: "A device address and size, like physical_entry." },
		{ name: "get_node_device()", kind: "function", where: "Drivers", header: "<DMA.h>", lib: "generic/dma/v1", href: "dma-for-drivers.html#devices", desc: "The DMA device of a device manager node." },
		{ name: "dma_device_info", kind: "struct", where: "Drivers", header: "<DMA.h>", lib: "generic/dma/v1", href: "dma-for-drivers.html#types", desc: "Mode, PCI address and IOMMU of a DMA device." },
		{ name: "B_DMA_MODULE_NAME", kind: "constant", where: "Drivers", header: "<DMA.h>", lib: "generic/dma/v1", href: "dma-for-drivers.html#overview", desc: "\"generic/dma/v1\", for get_module()." },
		// Guides & concepts
		{ name: "Porting to multi-user R5", kind: "guide", where: "Guides", header: "", lib: "", href: "porting-multi-user.html", desc: "What changes for a Haiku or BeOS program: home folders, rights, add-ons, root services, and the fixes." },
		{ name: "Accounts & sessions", kind: "guide", where: "Guides", header: "", lib: "", href: "accounts.html", desc: "User uid, home folders, admin changes, lock and log out, Try R5, the guest and Shared." },
		{ name: "Security architecture", kind: "guide", where: "Guides", header: "", lib: "", href: "security.html", desc: "The layers: kernel, accounts, uid 0 services, Admin Kit, asking, desktops, limits." },
		{ name: "Translations", kind: "guide", where: "Guides", header: "Catalog.h", lib: "localestub", href: "translations.html", desc: "B_TRANSLATE, DoCatalogs, the catalog files and Weblate." },
		{ name: "Interface guidelines", kind: "guide", where: "Guides", header: "", lib: "", href: "guidelines.html", desc: "Forms, cards, buttons, icons, settings pages, words." },
		{ name: "Linking a program", kind: "guide", where: "Start here", header: "", lib: "", href: "index.html#linking", desc: "Libraries, headers, and Jamfile rules for LibR5." },
		{ name: "Rules for LibR5", kind: "guide", where: "Start here", header: "", lib: "", href: "index.html#rules", desc: "Additive ABI, MIT license, sharp icons, system colors." },
		{ name: "Vulkan in a window", kind: "guide", where: "Guides", header: "<vulkan/vulkan_r5.h>", lib: "vulkan", href: "vulkan.html", desc: "VK_RFIVE_view_surface and software fallback." },
	];

	// Determine active top-level nav section
	let activeNav = "start";
	for (const g of groups) {
		for (const p of g.pages) {
			if (p.file === here || (p.groupFiles && p.groupFiles.includes(here))) {
				activeNav = g.nav;
			}
		}
	}
	if (here === "class-index.html") activeNav = "index";

	const pebble = `
		<svg viewBox="0 0 100 100" aria-hidden="true">
			<defs>
				<linearGradient id="r5book-grad" x1="12%" y1="12%" x2="88%" y2="88%">
					<stop offset="0%" stop-color="#0084ff"/>
					<stop offset="45%" stop-color="#3898ff"/>
					<stop offset="72%" stop-color="#65b891"/>
					<stop offset="100%" stop-color="#ffb800"/>
				</linearGradient>
			</defs>
			<path d="M50,8 C74,8 92,25 92,49 C92,74 73,92 49,92 C25,92 8,75 8,50 C8,24 27,8 50,8 Z
				M54,24 C42,24 37,32 43,42 C49,51 46,62 35,66 C26,69 27,77 41,77 C64,77 77,64 77,48 C77,33 66,24 54,24 Z"
				fill="url(#r5book-grad)" fill-rule="evenodd"/>
			<path d="M22,29 C30,17 44,12 58,14" fill="none" stroke="#ffffff"
				stroke-width="2.5" stroke-linecap="round" opacity="0.38"/>
		</svg>`;

	// Apply saved light/dark theme preference before rendering the toggle
	let savedTheme = null;
	try {
		savedTheme = localStorage.getItem("r5book-theme");
	} catch (e) {}
	if (savedTheme === "light" || savedTheme === "dark") {
		document.documentElement.dataset.theme = savedTheme;
	}

	function currentTheme() {
		const explicit = document.documentElement.dataset.theme;
		if (explicit === "light" || explicit === "dark") return explicit;
		return window.matchMedia && window.matchMedia("(prefers-color-scheme: dark)").matches
			? "dark"
			: "light";
	}

	const sunSvg = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><circle cx="12" cy="12" r="4"/><path d="M12 2v2M12 20v2M4.93 4.93l1.41 1.41M17.66 17.66l1.41 1.41M2 12h2M20 12h2M6.34 17.66l-1.41 1.41M19.07 4.93l-1.41 1.41"/></svg>';
	const moonSvg = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M21 12.79A9 9 0 1 1 11.21 3 7 7 0 0 0 21 12.79z"/></svg>';

	const header = document.createElement("header");
	header.className = "site-nav";
	header.innerHTML = `
		<a href="index.html" class="brand-lockup">
			${pebble}
			<div class="brand-lockup-text"><strong>R5Book</strong><span>for developers</span></div>
		</a>
		<nav class="nav-links">
			<a href="index.html" class="${activeNav === "start" ? "active" : ""}">Start here</a>
			<a href="index.html#kits" class="${activeNav === "kits" ? "active" : ""}">Kits</a>
			<a href="index.html#guides" class="${activeNav === "guides" ? "active" : ""}">Guides</a>
			<a href="haiku-additions.html" class="${activeNav === "reference" ? "active" : ""}">Reference</a>
			<a href="class-index.html" class="${activeNav === "index" ? "active" : ""}">Index</a>
			<div class="nav-search">
				<svg class="search-icon" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">
					<circle cx="11" cy="11" r="8"/><path d="M21 21l-4.35-4.35"/>
				</svg>
				<input type="search" id="r5-search" placeholder="Search classes, calls…" aria-label="Search R5Book" autocomplete="off" />
				<div class="search-results" id="r5-search-results"></div>
			</div>
			<button type="button" class="theme-toggle" id="r5-theme-toggle" aria-label="Switch light or dark mode"></button>
			<a href="https://github.com/r5-operating-system/r5os" class="nav-pill">GitHub</a>
		</nav>`;
	document.body.prepend(header);

	const themeBtn = document.getElementById("r5-theme-toggle");
	function updateThemeButton() {
		if (!themeBtn) return;
		const isDark = currentTheme() === "dark";
		themeBtn.innerHTML = isDark ? `${sunSvg}<span>Light</span>` : `${moonSvg}<span>Dark</span>`;
		themeBtn.title = isDark ? "Switch to light mode" : "Switch to dark mode";
	}
	updateThemeButton();
	if (themeBtn) {
		themeBtn.addEventListener("click", () => {
			const next = currentTheme() === "dark" ? "light" : "dark";
			document.documentElement.dataset.theme = next;
			try {
				localStorage.setItem("r5book-theme", next);
			} catch (e) {}
			updateThemeButton();
		});
	}

	// Wire up top-bar client-side search
	const searchInput = document.getElementById("r5-search");
	const searchBox = document.getElementById("r5-search-results");
	if (searchInput && searchBox) {
		searchInput.addEventListener("input", () => {
			const q = searchInput.value.trim().toLowerCase();
			if (!q) {
				searchBox.classList.remove("open");
				searchBox.innerHTML = "";
				return;
			}
			const hits = window.R5_SEARCH_INDEX.filter((item) =>
				item.name.toLowerCase().includes(q)
				|| item.where.toLowerCase().includes(q)
				|| item.desc.toLowerCase().includes(q)
				|| item.lib.toLowerCase().includes(q)
			).slice(0, 10);

			if (hits.length === 0) {
				searchBox.innerHTML = '<div class="sr-empty">No matching class, call, or guide.</div>';
			} else {
				searchBox.innerHTML = hits.map((h) =>
					`<a href="${h.href}"><span class="sr-name">${h.name}</span><span class="sr-where">${h.where}</span></a>`
				).join("");
			}
			searchBox.classList.add("open");
		});

		searchInput.addEventListener("keydown", (e) => {
			if (e.key === "Escape") {
				searchBox.classList.remove("open");
				searchInput.blur();
			} else if (e.key === "Enter") {
				const first = searchBox.querySelector("a");
				if (first) location.href = first.getAttribute("href");
			}
		});

		document.addEventListener("click", (e) => {
			if (!e.target.closest(".nav-search")) {
				searchBox.classList.remove("open");
			}
		});
	}

	// Render grouped contents sidebar: only the current page's sub-items are expanded
	const toc = document.querySelector("aside.toc");
	if (toc) {
		toc.innerHTML = groups.map((group) => {
			const pagesHtml = group.pages.map((p) => {
				const isGroupActive = p.groupFiles ? p.groupFiles.includes(here) : (p.file === here);
				const isExactCurrent = p.file === here;

				if (p.subpages) {
					const parentCls = isExactCurrent ? "current" : (isGroupActive ? "parent-active" : "");
					let html = `<a href="${p.file}" class="${parentCls}">${p.label}</a>`;
					if (isGroupActive) {
						html += `<div class="toc-sub-group">` + p.subpages.map((sp) => {
							const spCurrent = sp.file === here;
							let subHtml = `<a href="${sp.file}" class="sub${spCurrent ? " current" : ""}">${sp.label}</a>`;
							if (spCurrent) {
								subHtml += sp.items.map(([href, label]) =>
									`<a href="${href}" class="sub2">${label}</a>`
								).join("");
							}
							return subHtml;
						}).join("") + `</div>`;
					}
					return html;
				}

				let html = `<a href="${p.file}" class="${isExactCurrent ? "current" : ""}">${p.label}</a>`;
				if (isExactCurrent && p.items.length > 0) {
					html += `<div class="toc-sub-group">` + p.items.map(([href, label]) =>
						`<a href="${href}" class="sub">${label}</a>`
					).join("") + `</div>`;
				}
				return html;
			}).join("");

			return `<h4>${group.title}</h4>${pagesHtml}`;
		}).join("");
	}

	const footer = document.createElement("footer");
	footer.className = "site-footer";
	footer.innerHTML = `
		<div><strong>R5 Operating System</strong> &nbsp;&bull;&nbsp; R5Book, LibR5 developer guide</div>
		<div>
			<a href="index.html">R5Book</a>
			<a href="class-index.html">Index</a>
			<a href="../LIBR5.md">LIBR5.md</a>
			<a href="../ICONS.md">ICONS.md</a>
			<a href="https://github.com/r5-operating-system/r5os">GitHub</a>
		</div>`;
	document.body.append(footer);
})();


// The line glyphs of libr5icons.so, on the same 24 x 24 grid with a 2.2
// unit pen as glyph_paint() in R5Icons.cpp. Use <svg data-glyph="power">.
const R5_GLYPHS = {
	power: '<path d="M5.64 6.64 A9 9 0 1 0 18.36 6.64"/><path d="M12 2 V12"/>',
	restart: '<path d="M20.23 7.25 A9.5 9.5 0 1 0 20.61 16.01"/><path d="M20.5 3 V8.5 H15"/>',
	clock: '<circle cx="12" cy="12" r="10"/><path d="M12 6 V12 L16 14"/>',
	eye: '<path d="M1 12 A11.82 11.82 0 0 1 23 12"/><path d="M1 12 A11.82 11.82 0 0 0 23 12"/>'
		+ '<circle cx="12" cy="12" r="3"/>',
	"eye-off": '<g mask="url(#r5book-slash)"><path d="M1 12 A11.82 11.82 0 0 1 23 12"/>'
		+ '<path d="M1 12 A11.82 11.82 0 0 0 23 12"/><circle cx="12" cy="12" r="3"/></g>'
		+ '<path d="M2 2 L22 22"/>',
	"log-out": '<path d="M9 3 H4 V21 H9"/><path d="M9 12 H21"/><path d="M16 7 L21 12 L16 17"/>',
};

(function () {
	const defs = document.createElementNS("http://www.w3.org/2000/svg", "svg");
	defs.setAttribute("width", "0");
	defs.setAttribute("height", "0");
	defs.style.position = "absolute";
	defs.innerHTML = '<mask id="r5book-slash" maskUnits="userSpaceOnUse" x="0" y="0" width="24" height="24">'
		+ '<rect width="24" height="24" fill="white"/>'
		+ '<path d="M1 1 L23 23" stroke="black" stroke-width="4.8"/></mask>';
	document.body.append(defs);

	document.querySelectorAll("svg[data-glyph]").forEach((svg) => {
		svg.setAttribute("viewBox", "0 0 24 24");
		svg.setAttribute("fill", "none");
		svg.setAttribute("stroke", svg.getAttribute("stroke") || "currentColor");
		svg.setAttribute("stroke-width", "2.2");
		svg.setAttribute("stroke-linecap", "round");
		svg.setAttribute("stroke-linejoin", "round");
		svg.innerHTML = R5_GLYPHS[svg.dataset.glyph] || "";
	});
})();
