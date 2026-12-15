# Switches

Status: desktop. Based on Chromium 159.

## Goal

Discord "UI Refresh", idea 5: switches like macOS's, on every platform, so
the browser looks of a piece with the system and the same everywhere.

## Desktop

- **Web pages** (the settings window, the space editor, the sync page,
  chrome://downloads and chrome://extensions through `cr_toggle.css`)
  already drew macOS's switch: a 34×20 pill, grey off and the accent on,
  a white 16 DIP knob with a shadow that slides 14 DIP.
- **Native switches** (`views::ToggleButton`: page info's rows, the ad
  blocker's, dark mode's and the others Compass adds there, upstream's
  dialogs) were Material's: a 26×16 track, a thumb that grows from 8 to 12
  DIP when on, and a hover halo. Now they draw the web pages' switch:
  - the shape, `ui-views-controls-button-toggle_button.cc.patch`: a 34×20
    track, a 16 DIP thumb on and off, the thumb's shadow by default, no ink
    drop;
  - the colors, `compass::AddCompassColorMixers()`: the track in the
    space's color (the system blue without one; lighter on dark
    backgrounds, as toasts' buttons) on, the text color at 20% off, faded
    when disabled; a white thumb; no hover or pressed color.
- **Android** keeps Material's switch: it's what the system's own settings
  show there. **iOS** uses the system's.

## Tests

`CompassColorMixersTest.SwitchesLookLikeMacOs`. The shape, by hand: page
info on a site (the ad blocker's row), light and dark, a tinted space.
