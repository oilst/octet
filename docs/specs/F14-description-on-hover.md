# F14: Track description only on hover

The [common rules](README.md) apply.

## Goal

The pads are easier to read. The prompt of a track shows only when the pointer is on its title.

## Behaviour

- A pad shows the title of the track, but not the prompt below it. The text "No prompt" also goes away.
- If the pointer is on the title of a pad, a tooltip shows the complete prompt. Without a prompt, there is no tooltip at
  the title.
- The title in the side panel does the same.
- On all other places of the pad, the tooltip shows the message of the track, as today. If the track has a message and
  the pointer is on the title, the tooltip has the prompt, an empty line and the message.
- A line break in the prompt becomes a space, and a very long prompt is cut after 600 characters with "…". So the
  tooltip always fits on the screen.
- A screen reader gets the prompt as the first part of the description of the pad: "Prompt: …" (U6).
- The version list and the prompt field do not change.

## Layout

The free height goes to the knobs first, up to their largest size, and then to the step bars. The knobs keep the same
place on all pads (F7), also on a pad without knob pages. At 800 x 512, no control gets smaller than today.

## Decisions

| Decision | Source |
|---|---|
| The grey text on all pads goes away. A tooltip at the title shows it | owner |
| The title of the side panel has the same tooltip | owner |
| The free space goes to the knobs and the step bars | owner |
| The tooltip has 600 characters of the prompt at most, without its line breaks | spec |

## Design

`TrackPad` overrides `getTooltip()` and looks at the position of the pointer. The tooltip text comes from one function
in `TrackView.cpp`, and the side panel uses it also. `Content` of the side panel becomes a `juce::TooltipClient`, with
the tooltip only in the area of the title.

## Tests

- The tooltip on the title has the prompt. Beside the title, it has only the message.
- A prompt with 2000 characters gives a tooltip with 601 characters at most, and it is valid UTF-8.
- A prompt with 1000 short lines gives a tooltip that fits in the smallest window.
- The description of the pad has the prompt.
- At 800 x 512, 1180 x 756 and 1600 x 1024, the controls of a pad do not overlap, and no knob is lower than before.
