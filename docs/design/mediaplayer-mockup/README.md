# MediaPlayer mockup

`index.html` shows the new MediaPlayer at 1:1, font size 12. The part after `#` chooses the picture: `#film-mo-d-glass` is a film, R5 Modern, dark, with glass. `pictures/` has the overviews, and `0-sketch-and-now.png` puts them beside the sketches of 18 Nov 2026. All names and films are made up.

Chosen by the owner on 31 Dec 2026, on top of the choices of 18 Nov 2026:

1. **Play on** stands at the right, after the volume, with the size of the other buttons. In full screen only "leave full screen" stands to the right of it.
2. **Time:** elapsed at the left, remaining at the right. A click on the right one switches between remaining and the whole length.
3. **A song on a TV:** the line under the title says "Playing on" and the name of the device, in place of the artist and the format.
4. **The bar in full screen** is dark in every theme, with and without a graphics card.
5. **Classic (Haiku)** has the same layout, with Haiku's own frame, colours and buttons, without glass and without round corners (`#film-cl-c-flat`).

| Piece | There already | Missing |
|---|---|---|
| Window and glass | `set_window_glass()`, `BChromeMenuBar` | nothing |
| Buttons | `BButton` with `r5_button_set_glyph()`, `PlayOnButton` | one size for all |
| Symbols | volume, muted, Play on, square (stop) | play, pause, previous, next, full screen, leave full screen (`libr5icons.so`) |
| Seek line and volume | MediaPlayer's `SeekSlider` and `VolumeSlider` on Haiku's `BSlider` | one thin slider that grows under the mouse, shared in `libr5ui.so` |
| Times | `DurationView` | a second one at the left |
| Cover | the FFmpeg reader gives it as a video track | a sign in the reader that the track is a cover |
| Icon without a cover | `r5_file_icon_bitmap()`, `r5_mime_icon_bitmap()` | nothing |
| What plays | title and artist from `Controller` and `PlaylistItem` | the view with cover, title and line |
| Bar in full screen | `set_window_glass()`, `set_window_transition()`, Haiku's floating subset window | the small window, with controls of its own |
| Peak meter | `PeakView` | a slim form, and the setting that shows it |
| File info | `BCard`, all fields of `InfoWin` | the layout, and the line about HDR |
| On the TV, and the red note | `PlayOnView`, `PlayOnNote` | nothing |
| HDR label | `VideoView::SetHDR()` | nothing |
