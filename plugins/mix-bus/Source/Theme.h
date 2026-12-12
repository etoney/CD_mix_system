#pragma once
// Mix Bus draws with the Mix System theme (shared/NeonTheme.h). The names below are the ones the editor's code
// grew up with; they now point at the neon palette, so every part of the editor speaks the new look.
#include <juce_gui_basics/juce_gui_basics.h>
#include "NeonTheme.h"

namespace pal
{
const juce::Colour ironDark    = neo::panel;     // panel fill
const juce::Colour iron        = neo::edgeHi;
const juce::Colour rustDeep    = neo::edge;      // quiet borders
const juce::Colour rust        = neo::edgeHi;    // borders
const juce::Colour rustLight   = neo::cyan;      // highlights
const juce::Colour paint       = neo::text;      // text
const juce::Colour paintDim    = neo::textDim;
const juce::Colour signal      = neo::purple;    // active things
const juce::Colour signalHot   = neo::cyan;      // the thing you're on / what needs you
const juce::Colour hazard      = neo::amber;     // warnings
const juce::Colour screen      = neo::well;      // insets
const juce::Colour leather     = neo::panelHi;
const juce::Colour leatherDark = neo::bg;
}

namespace tex
{
inline juce::Font stencil (float size) { return neo::caps (size * 0.8f); }          // titles and labels
inline juce::Font plainBold (float size) { return neo::font (size, true); }
inline void distress (juce::Image&, float, float, int) {}                              // no more wear and rust
inline juce::Image distressedText (const juce::String& text, int w, int h, juce::Font font, juce::Colour col,
                                   juce::Justification just, float scale, float, int, float kerning = 0.0f)
{
    juce::Image img (juce::Image::ARGB, juce::jmax (1, juce::roundToInt ((float) w * scale)), juce::jmax (1, juce::roundToInt ((float) h * scale)), true);
    juce::Graphics g (img);
    g.addTransform (juce::AffineTransform::scale (scale));
    g.setColour (col);
    g.setFont (font.withExtraKerningFactor (juce::jmax (kerning, font.getExtraKerningFactor())));
    g.drawFittedText (text, 0, 0, w, h, just, 1, 0.55f);
    return img;
}
}

inline void drawCastleCrest (juce::Graphics& g, juce::Rectangle<float> r) { neo::drawMark (g, r); }
