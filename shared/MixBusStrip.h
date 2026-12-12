#pragma once
// MIX BUS strip: the line every Mix System track plugin shows for Mix Bus. A lamp (linked or not), the
// track's ROLE, and what Mix Bus set here: MIX FIT (its tone moves) and MIX TRIM. Hover for the details.
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "TrackLink.h"

namespace mixfit
{
class MixBusStrip : public juce::Component, public juce::SettableTooltipClient
{
public:
    struct Look
    {
        std::function<juce::Font (float)> stencil, body;
        juce::Colour hot, dim, paint, ok;
    };

    MixBusStrip (juce::AudioProcessorValueTreeState& s, TrackLink& l, const juce::StringArray& roles, Look lk)
        : apvts (s), link (l), look (std::move (lk)), roleNames (roles)
    {
        role.addItem ("AUTO", 1);
        for (int i = 0; i < roles.size(); ++i) role.addItem (roles[i].toUpperCase(), i + 2);
        role.setTooltip ("ROLE: what this track is, so Mix Bus plans it right. AUTO reads the DAW's track name.");
        addAndMakeVisible (role);
        roleAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "role", role);
        refresh();
    }

    // message thread, a few times a second
    void refresh()
    {
        const bool linked = link.masterNearby();
        const auto fit = readFit (apvts);
        int moves = 0;
        juce::StringArray detail;
        for (int i = 0; i < kTone; ++i)
            if (fit.toneOn && std::abs (fit.g[i]) >= 0.1f)
            {
                ++moves;
                detail.add ((fit.f[i] >= 1000.0f ? juce::String (fit.f[i] / 1000.0f, 1) + " kHz " : juce::String (juce::roundToInt (fit.f[i])) + " Hz ")
                            + (fit.g[i] > 0 ? "+" : "") + juce::String (fit.g[i], 1) + " dB");
            }
        juce::String text;
        if (moves == 0 && std::abs (fit.trimDb) < 0.05f) text = linked ? "MIX FIT FLAT" : "";
        else text = "MIX FIT " + (moves == 0 ? juce::String ("FLAT") : juce::String (moves) + (moves == 1 ? " MOVE" : " MOVES"))
                    + "  //  TRIM " + (fit.trimDb > 0 ? "+" : "") + juce::String (fit.trimDb, 1) + " dB";
        const auto autoRole = "AUTO: " + link.guessRole (link.getTrackName()).toUpperCase();
        if (role.getItemText (0) != autoRole)   // rebuilt, so the box shows the new name (no change reaches ROLE)
        {
            const int sel = juce::jmax (1, role.getSelectedId());
            role.clear (juce::dontSendNotification);
            role.addItem (autoRole, 1);
            for (int i = 0; i < roleNames.size(); ++i) role.addItem (roleNames[i].toUpperCase(), i + 2);
            role.setSelectedId (sel, juce::dontSendNotification);
        }
        if (linked != wasLinked || text != summary)
        {
            wasLinked = linked; summary = text;
            setTooltip (juce::String (linked ? "Linked to Mix Bus on your master bus." : "Mix Bus isn't on the master bus (or hasn't started yet).")
                        + (moves > 0 ? "\nMIX FIT, set by Mix Bus to fit this track into the mix: " + detail.joinIntoString (", ") : juce::String())
                        + "\nMIX FIT and MIX TRIM are Mix Bus's part, last in the chain. Fine-tune anything by ear: Mix Bus's POLISH keeps your moves.");
            repaint();
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        role.setBounds (r.removeFromRight (150).reduced (0, 1));
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        r.removeFromRight (156.0f);
        const auto lamp = r.removeFromLeft (12.0f).withSizeKeepingCentre (8.0f, 8.0f);
        g.setColour (wasLinked ? look.ok : look.dim.withAlpha (0.5f));
        g.fillEllipse (lamp);
        r.removeFromLeft (4.0f);
        g.setFont (look.stencil (12.5f).withExtraKerningFactor (0.12f));
        g.setColour (wasLinked ? look.hot : look.dim);
        const juce::String head = "MIX BUS";
        g.drawText (head, r.removeFromLeft (62.0f).toNearestInt(), juce::Justification::centredLeft);
        g.setFont (look.body (10.5f).withExtraKerningFactor (0.1f));
        g.setColour (look.paint);
        g.drawFittedText (wasLinked ? summary : juce::String ("NOT FOUND ON THE MASTER BUS"), r.toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
    }

private:
    juce::AudioProcessorValueTreeState& apvts;
    TrackLink& link;
    Look look;
    juce::StringArray roleNames;
    juce::ComboBox role;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> roleAttach;
    bool wasLinked = false;
    juce::String summary { "?" };
};
} // namespace mixfit
