#include "PluginEditor.h"
#include "Theme.h"

#ifndef JucePlugin_VersionString
 #define JucePlugin_VersionString "dev"
#endif

static juce::Font ledFont (float size) { return neo::caps (size * 1.05f, false); }
static juce::Font bodyFont (float size) { return juce::Font (juce::FontOptions (size)); }

static juce::Colour sevColour (mst::Sev s)
{
    switch (s)
    {
        case mst::Sev::fix: return pal::signalHot;
        case mst::Sev::check: return pal::hazard;
        case mst::Sev::good: return neo::good;   // oxidised brass-green: "fine"
        default: return pal::paintDim;
    }
}

// how far off a reading is, as a colour (|z| in standard deviations)
static juce::Colour zColour (float z)
{
    const float a = std::abs (z);
    if (a >= 2.5f) return pal::signalHot;
    if (a >= 1.5f) return pal::hazard;
    return pal::paint;
}

static juce::String mmss (double s)
{
    const int t = (int) s;
    return juce::String (t / 60).paddedLeft ('0', 2) + ":" + juce::String (t % 60).paddedLeft ('0', 2);
}

//==============================================================================
MasterLookAndFeel::MasterLookAndFeel() {}   // the Mix System's neon look (shared/NeonTheme.h)

// marker for what AUTO FIX chose: slider property "auto" holds the value (absent = no marker)
static bool autoPos (juce::Slider& s, double& proportion)
{
    const auto v = s.getProperties()["auto"];
    if (v.isVoid()) return false;
    proportion = s.valueToProportionOfLength ((double) v);
    return true;
}

//==============================================================================
void GenreBar::setGenres (juce::StringArray i, juce::StringArray n)
{
    ids = std::move (i); names = std::move (n);
    repaint();
}

int GenreBar::segmentAt (juce::Point<int> p) const
{
    if (ids.isEmpty()) return -1;
    return juce::jlimit (0, ids.size() - 1, p.x * ids.size() / juce::jmax (1, getWidth()));
}

void GenreBar::mouseDown (const juce::MouseEvent& e)
{
    const int i = segmentAt (e.getPosition());
    if (i >= 0 && onPick) onPick (ids[i]);
}

void GenreBar::mouseMove (const juce::MouseEvent& e) { const int h = segmentAt (e.getPosition()); if (h != hover) { hover = h; repaint(); } }

void GenreBar::paint (juce::Graphics& g)
{
    // a row of pills: the one you picked glows; a lamp marks the one your mix sounds like
    const int n = ids.size();
    if (n == 0) return;
    const float sw = (float) getWidth() / (float) n;
    for (int i = 0; i < n; ++i)
    {
        auto r = juce::Rectangle<float> ((float) i * sw, 0, sw, (float) getHeight()).reduced (3.0f, 2.0f);
        const bool on = ids[i] == selected, hi = i == hover, det = ids[i] == detected;
        if (on)
        {
            juce::Path pth; pth.addRoundedRectangle (r, 8.0f);
            juce::DropShadow (neo::cyan.withAlpha (0.35f), 12, {}).drawForPath (g, pth);
            g.setGradientFill (juce::ColourGradient (neo::cyan.withAlpha (0.22f), r.getX(), r.getY(), neo::purple.withAlpha (0.18f), r.getRight(), r.getBottom(), false));
        }
        else g.setColour (hi ? neo::panelHi.brighter (0.08f) : neo::well);
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (on ? neo::cyan : (hi ? neo::edgeHi : neo::edge));
        g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, on ? 1.4f : 1.0f);
        if (det) neo::drawLamp (g, { r.getX() + 10.0f, r.getY() + 10.0f }, 2.5f, neo::amber, true);
        auto tr = r.reduced (8, 3);
        const auto parts = juce::StringArray::fromTokens (names[i], "|", "");
        g.setColour (on ? neo::text : neo::text.withAlpha (0.82f));
        g.setFont (neo::caps (12.5f));
        g.drawFittedText (parts[0], tr.removeFromTop (tr.getHeight() * 0.6f).toNearestInt(), juce::Justification::centredBottom, 1, 0.6f);
        g.setColour (det && ! on ? neo::amber : neo::textDim);
        g.setFont (neo::caps (8.5f, false));
        g.drawFittedText (det && ids[i] != "auto" ? juce::String ("SOUNDS LIKE THIS") : parts[1], tr.toNearestInt(), juce::Justification::centredTop, 1, 0.6f);
    }
}


//==============================================================================
Selector::Selector (juce::RangedAudioParameter* p, juce::StringArray l, float fs) : labels (std::move (l)), fontSize (fs)
{
    if (p != nullptr)
    {
        att = std::make_unique<juce::ParameterAttachment> (*p, [this] (float v) { index = juce::roundToInt (v); repaint(); if (onChange) onChange (index); });
        att->sendInitialUpdate();
    }
}

int Selector::segmentAt (juce::Point<int> p) const
{
    if (labels.isEmpty()) return -1;
    return juce::jlimit (0, labels.size() - 1, p.x * labels.size() / juce::jmax (1, getWidth()));
}

void Selector::mouseDown (const juce::MouseEvent& e)
{
    const int i = segmentAt (e.getPosition());
    if (i < 0) return;
    if (att != nullptr) att->setValueAsCompleteGesture ((float) i);
    else { index = i; repaint(); if (onChange) onChange (i); }
}

void Selector::mouseMove (const juce::MouseEvent& e) { const int h = segmentAt (e.getPosition()); if (h != hover) { hover = h; repaint(); } }

void Selector::paint (juce::Graphics& g)
{
    // a segmented switch: dark track, the chosen segment lit
    const int n = labels.size();
    const float alpha = isEnabled() ? 1.0f : 0.4f;
    auto all = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (neo::well); g.fillRoundedRectangle (all, 8.0f);
    g.setColour (neo::edge); g.drawRoundedRectangle (all, 8.0f, 1.0f);
    const float sw = all.getWidth() / (float) juce::jmax (1, n);
    for (int i = 0; i < n; ++i)
    {
        auto r = juce::Rectangle<float> (all.getX() + (float) i * sw, all.getY(), sw, all.getHeight()).reduced (3.0f);
        const bool on = i == index, hi = i == hover;
        if (on)
        {
            g.setGradientFill (juce::ColourGradient (neo::cyan.withAlpha (0.28f * alpha), r.getX(), r.getY(), neo::blue.withAlpha (0.2f * alpha), r.getRight(), r.getBottom(), false));
            g.fillRoundedRectangle (r, 6.0f);
            g.setColour (neo::cyan.withAlpha (0.8f * alpha)); g.drawRoundedRectangle (r, 6.0f, 1.0f);
        }
        else if (hi) { g.setColour (neo::panelHi); g.fillRoundedRectangle (r, 6.0f); }
        g.setColour ((on ? neo::text : neo::textDim).withMultipliedAlpha (alpha));
        g.setFont (neo::caps (juce::jmin (12.0f, fontSize * 0.8f)));
        g.drawFittedText (labels[i], r.reduced (4, 1).toNearestInt(), juce::Justification::centred, 1, 0.6f);
    }
}


//==============================================================================
void StepList::paint (juce::Graphics& g)
{
    // the step you're on, in full: what it means and what to press
    static const char* titles[] = { "LISTEN", "REPORT", "PRESCRIPTION", "APPLY", "REFINE", "POLISH" };
    const int i = juce::jlimit (0, 5, current);
    auto r = getLocalBounds().toFloat().reduced (10.0f, 8.0f);
    g.setColour (pal::paintDim);
    g.setFont (tex::stencil (11.5f).withExtraKerningFactor (0.12f));
    g.drawText ("STEP " + juce::String (i + 1) + " OF 6", r.removeFromTop (16.0f).toNearestInt(), juce::Justification::centredLeft);
    g.setColour (neo::text);
    g.setFont (tex::stencil (22.0f).withExtraKerningFactor (0.08f));
    g.drawText (titles[i], r.removeFromTop (30.0f).toNearestInt(), juce::Justification::centredLeft);
    r.removeFromTop (4.0f);
    juce::AttributedString as;
    as.append (details[i], bodyFont (13.0f), pal::paint);
    as.setWordWrap (juce::AttributedString::byWord);
    juce::TextLayout tl; tl.createLayout (as, r.getWidth());
    tl.draw (g, r.withHeight (juce::jmin (r.getHeight(), tl.getHeight())));
}

//==============================================================================
int StepBar::stepAt (juce::Point<int> p) const { return juce::jlimit (0, 5, p.x * 6 / juce::jmax (1, getWidth())); }
void StepBar::mouseMove (const juce::MouseEvent& e) { const int h = stepAt (e.getPosition()); if (h != hover) { hover = h; repaint(); } }
void StepBar::mouseDown (const juce::MouseEvent& e) { const int i = stepAt (e.getPosition()); if (i <= open && onPick) onPick (i); }

void StepBar::paint (juce::Graphics& g)
{
    static const char* titles[] = { "LISTEN", "REPORT", "PRESCRIBE", "APPLY", "REFINE", "POLISH" };
    const float sw = (float) getWidth() / 6.0f, h = (float) getHeight(), tip = 12.0f;
    for (int i = 0; i < 6; ++i)
    {
        // a chevron: each step points at the next
        const float x0 = (float) i * sw + 2.0f, x1 = (float) (i + 1) * sw - 2.0f;
        juce::Path pth;
        pth.startNewSubPath (x0, 2.0f);
        pth.lineTo (x1 - (i < 5 ? tip : 0.0f), 2.0f);
        if (i < 5) pth.lineTo (x1, h * 0.5f);
        pth.lineTo (x1 - (i < 5 ? tip : 0.0f), h - 2.0f);
        pth.lineTo (x0, h - 2.0f);
        if (i > 0) pth.lineTo (x0 + tip, h * 0.5f);
        pth.closeSubPath();
        const bool done = i < now, here = i == now, locked = i > open, onPage = (i <= 1) == (page == 0), hi = i == hover && ! locked;
        if (here)
        {
            juce::DropShadow (pal::signalHot.withAlpha (0.45f), 10, {}).drawForPath (g, pth);
            g.setGradientFill (juce::ColourGradient (neo::edgeHi, 0, 0, neo::panel, 0, h, false));
        }
        else
            g.setGradientFill (juce::ColourGradient (hi ? neo::edgeHi : neo::edge, 0, 0, neo::well, 0, h, false));
        g.fillPath (pth);
        g.setColour (here ? pal::signalHot : (onPage && ! locked ? pal::rustLight : neo::edgeHi));
        g.strokePath (pth, juce::PathStrokeType (here ? 1.6f : (onPage && ! locked ? 1.3f : 1.0f)));

        auto r = juce::Rectangle<float> (x0 + (i > 0 ? tip + 4.0f : 8.0f), 0, x1 - x0 - (i > 0 ? tip + 4.0f : 8.0f) - tip, h);
        auto badge = r.removeFromLeft (20.0f).withSizeKeepingCentre (18.0f, 18.0f);
        g.setColour (done ? neo::good : (here ? pal::signalHot : (locked ? neo::edge : pal::rustDeep)));
        g.fillEllipse (badge);
        g.setColour (done ? neo::panel : (locked ? pal::paintDim.withAlpha (0.5f) : pal::paint));
        g.setFont (tex::stencil (11.0f));
        g.drawText (done ? juce::String ("OK") : juce::String (i + 1), badge.toNearestInt(), juce::Justification::centred);
        r.removeFromLeft (6.0f);
        g.setColour (here ? neo::text : (locked ? pal::paintDim.withAlpha (0.45f) : pal::paint.withAlpha (done ? 0.75f : 0.9f)));
        g.setFont (tex::stencil (14.5f).withExtraKerningFactor (0.08f));
        g.drawFittedText (titles[i], r.toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
    }
}

//==============================================================================
static int plugOrder (const juce::String& kind)
{
    // Dead Air right after the amp sim, Flatliner before the levelling, The Servant, then Dominatrix's
    // saturation (bass) or Cutthroat's clip (drums), and Low Blow's duck last
    if (kind == "buzzkill") return 0;
    if (kind == "flatliner") return 1;
    if (kind == "servant") return 2;
    if (kind == "dominatrix") return 3;
    if (kind == "chopshop") return 4;
    if (kind == "lowblow") return 5;
    return 6;
}

void TrackChainList::setRows (std::vector<Row> r, int width)
{
    rows = std::move (r);
    setSize (width, juce::jmax (1, (int) rows.size() * rowH));
    repaint();
}

juce::String TrackChainList::getTooltip()
{
    const int i = getMouseXYRelative().y / rowH;
    return juce::isPositiveAndBelow (i, (int) rows.size()) ? rows[(size_t) i].tip : juce::String();
}

void TrackChainList::paint (juce::Graphics& g)
{
    const auto ok = neo::good;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const auto& row = rows[i];
        auto r = juce::Rectangle<float> (0, (float) i * rowH, (float) getWidth(), (float) rowH).reduced (0, 2);
        if (i % 2 == 0) { g.setColour (juce::Colours::white.withAlpha (0.03f)); g.fillRoundedRectangle (r, 3.0f); }
        r = r.reduced (4, 1);
        auto top = r.removeFromTop (16);
        top.removeFromLeft (2);
        g.setColour (pal::paintDim); g.setFont (ledFont (10.0f));
        g.drawFittedText (row.role.toUpperCase(), top.removeFromRight (112).toNearestInt(), juce::Justification::centredRight, 1, 0.8f);
        g.setColour (pal::paint); g.setFont (tex::stencil (13.0f).withExtraKerningFactor (0.05f));
        g.drawFittedText (row.track.toUpperCase(), top.toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);

        // the chain, each plugin with a lamp: green = linked to The Master, red = add it, yellow = joined late
        auto line = r.withTrimmedLeft (12);
        auto labelOf = [] (const Plug& p, int n) { return juce::String (n) + " " + p.name.toUpperCase() + (p.status == 3 ? " (GONE)" : ""); };
        float fs = 12.0f, total = 0;
        for (; fs >= 9.0f; fs -= 0.5f)
        {
            const auto f = tex::stencil (fs).withExtraKerningFactor (0.04f);
            total = 0;
            for (size_t k = 0; k < row.plugs.size(); ++k)
                total += 11.0f + (float) juce::GlyphArrangement::getStringWidthInt (f, labelOf (row.plugs[k], (int) k + 1)) + (k + 1 < row.plugs.size() ? 18.0f : 0.0f);
            if (total <= line.getWidth()) break;
        }
        const auto f = tex::stencil (fs).withExtraKerningFactor (0.04f);
        g.setFont (f);
        float x = line.getX();
        for (size_t k = 0; k < row.plugs.size(); ++k)
        {
            const auto& p = row.plugs[k];
            const auto label = labelOf (p, (int) k + 1);
            const bool on = p.status == 0 || p.status == 2;   // linked to The Master (2: not planned yet, UPDATE does it)
            const auto col = on ? ok : (p.status == 4 ? pal::paintDim : pal::signalHot);
            auto lamp = juce::Rectangle<float> (7, 7).withCentre ({ x + 3.5f, line.getCentreY() });
            if (on) { juce::Path lp; lp.addEllipse (lamp); juce::DropShadow (ok.withAlpha (0.6f), 5, {}).drawForPath (g, lp); g.setColour (ok); g.fillEllipse (lamp); }
            else { g.setColour (col); g.drawEllipse (lamp.reduced (0.5f), 1.4f); }
            x += 11.0f;
            const float w = (float) juce::GlyphArrangement::getStringWidthInt (f, label) + 2.0f;
            g.setColour (on ? ok.brighter (0.25f) : col);
            g.drawText (label, juce::Rectangle<float> (x, line.getY(), w, line.getHeight()).toNearestInt(), juce::Justification::centredLeft, false);
            x += w;
            if (k + 1 < row.plugs.size())
            {
                g.setColour (pal::rustLight.withAlpha (0.8f)); g.drawText (">", juce::Rectangle<float> (x, line.getY(), 16, line.getHeight()).toNearestInt(), juce::Justification::centred);
                x += 16;
            }
        }
    }
}

ChainView::ChainView()
{
    tracksView.setViewedComponent (&trackList, false);
    tracksView.setScrollBarsShown (true, false);
    tracksView.setScrollBarThickness (8);
    tracksView.setSingleStepSizes (10, TrackChainList::rowH);
    tracksView.getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, pal::rust);
    tracksView.getVerticalScrollBar().setColour (juce::ScrollBar::trackColourId, neo::panel);
    addChildComponent (tracksView);
}

juce::Rectangle<float> ChainView::tracksArea() const
{
    auto r = getLocalBounds().toFloat().reduced (12, 8);
    return r.removeFromRight (r.getWidth() * 0.46f);
}

void ChainView::resized()
{
    tracksView.setBounds (tracksArea().withTrimmedTop (20).toNearestInt());
    trackList.setRows ({}, tracksView.getWidth() - 10);
}

void ChainView::rebuildTracks (const std::vector<mst::ChainPlan::TrackAdd>& adds)
{
    std::vector<TrackChainList::Row> rows;
    auto rowFor = [&] (const juce::String& name) -> TrackChainList::Row&
    {
        const auto key = name.isNotEmpty() ? name : juce::String ("(unnamed track)");
        for (auto& r : rows) if (r.track.equalsIgnoreCase (key)) return r;
        rows.push_back ({ key, {}, {}, {} });
        return rows.back();
    };
    for (auto& t : tracks)
    {
        auto& row = rowFor (t.name);
        TrackChainList::Plug p;
        p.kind = t.kind; p.name = t.display.isNotEmpty() ? t.display : mst::plugDisplayName (t.kind); p.order = plugOrder (t.kind);
        p.status = ! t.linked ? 3 : (t.planned ? 0 : 2);
        row.plugs.push_back (p);
        if (t.kind == "servant") row.role = t.role;
        else if (row.role.isEmpty()) row.role = t.role;
        const auto line = p.name + ": " + (t.linked ? t.summary : juce::String ("not linked any more"));
        row.tip << (row.tip.isEmpty() ? "" : "\n") << line;
    }
    // a Flatliner already on a vocal bus answers "put Flatliner on a lead / backing vocal bus": show the bus, not the advice
    bool leadBus = false, backBus = false, gtrBus = false;
    for (auto& t : tracks)
        if (t.kind == "flatliner" && t.name.containsIgnoreCase ("bus")) (mst::guitarName (t.name) ? gtrBus : (mst::backingName (t.name) ? backBus : leadBus)) = true;
    for (auto& a : adds)
    {
        if (a.kind == "flatliner" && ((a.track == "a lead vocal bus" && leadBus) || (a.track == "a backing vocal bus" && backBus) || (a.track == "a lead guitar bus" && gtrBus))) continue;
        auto& row = rowFor (a.track.isNotEmpty() ? a.track : juce::String ("Guitar and bass tracks"));
        if (a.track.isEmpty()) row.role = "amp noise";
        bool have = false;
        for (auto& p : row.plugs) if (p.kind == a.kind) have = true;
        if (! have) row.plugs.push_back ({ a.kind, mst::plugDisplayName (a.kind), 1, plugOrder (a.kind) });
        row.tip << (row.tip.isEmpty() ? "" : "\n") << "ADD " << mst::plugDisplayName (a.kind) << ": " << a.why;
    }
    // every track with a helper needs The Servant too (it's what tells The Master the track's role and sound)
    int servants = 0;
    for (auto& r : rows)
    {
        bool hasServant = false;
        for (auto& p : r.plugs) if (p.kind == "servant") hasServant = true;
        if (hasServant) { ++servants; continue; }
        if (r.track == "Guitar and bass tracks") continue;
        if (r.track.containsIgnoreCase ("bus")) continue;   // a bus carries tracks that have their own track plugins
        auto which = mst::systemPluginForTrack (r.track);
        if (which.isEmpty()) which = "Its track plugin";
        r.plugs.push_back ({ "servant", which, 1, plugOrder ("servant") });
        r.tip << (r.tip.isEmpty() ? "" : "\n") << "ADD " << which << " (Vocals, Guitar, Bass, Drums or Keys, whichever this track is): check its ROLE, so Mix Bus knows what this track is and can balance it.";
    }
    for (auto& r : rows)
        std::stable_sort (r.plugs.begin(), r.plugs.end(), [] (const TrackChainList::Plug& a, const TrackChainList::Plug& b) { return a.order < b.order; });
    // tracks that need something added come first
    std::stable_sort (rows.begin(), rows.end(), [] (const TrackChainList::Row& a, const TrackChainList::Row& b)
    {
        auto needs = [] (const TrackChainList::Row& r) { for (auto& p : r.plugs) if (p.status == 1 || p.status == 3) return true; return false; };
        return needs (a) && ! needs (b);
    });
    // the standing instruction, last: The Servant on every track you want balanced
    rows.push_back ({ servants == 0 ? juce::String ("Your tracks") : juce::String ("Any other track"), "set its ROLE",
                      "Put its track plugin on every track you want balanced (Vocals, Guitar, Bass, Drums or Keys) and check its ROLE. "
                      "Then press RESET on Mix Bus and play the song, so each one hears its track.",
                      { { "servant", "Vocals / Guitar / Bass / Drums / Keys", servants == 0 && stage >= 1 ? 1 : 4, 2 } } });
    const int y = tracksView.getViewPositionY();
    trackList.setRows (std::move (rows), tracksView.getWidth() - 10);
    tracksView.setVisible (! trackList.empty());
    tracksView.setViewPosition (0, y);
}

void ChainView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (pal::screen); g.fillRoundedRectangle (r, 4.0f);
    g.setColour (neo::edge); g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
    r = r.reduced (12, 8);
    auto right = r.removeFromRight (r.getWidth() * 0.46f);
    r.removeFromRight (14);
    g.setColour (neo::text.withAlpha ((juce::uint8) 0x30)); g.drawVerticalLine ((int) right.getX() - 7, right.getY(), right.getBottom());

    // ---- right: the tracks (The Servant)
    {
        auto rr = right;
        g.setColour (pal::rustLight); g.setFont (tex::stencil (13.0f).withExtraKerningFactor (0.08f));
        auto head = rr.removeFromTop (17);
        if (! trackList.empty())
        {
            // key: green lamp = linked to The Master, red ring = add it
            auto key = head.removeFromRight (128); head.removeFromRight (10);
            g.setFont (ledFont (9.0f));
            g.setColour (neo::good); g.fillEllipse (key.getX(), key.getCentreY() - 3, 6, 6);
            g.drawText ("LINKED", key.withTrimmedLeft (9).removeFromLeft (52).toNearestInt(), juce::Justification::centredLeft);
            g.setColour (pal::signalHot); g.drawEllipse (key.getX() + 62, key.getCentreY() - 3, 6, 6, 1.2f);
            g.drawText ("ADD IT", key.withTrimmedLeft (71).toNearestInt(), juce::Justification::centredLeft);
            g.setColour (pal::rustLight); g.setFont (tex::stencil (13.0f).withExtraKerningFactor (0.08f));
        }
        g.drawFittedText ("YOUR TRACKS  //  PLUGINS, IN ORDER", head.toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
        if (trackList.empty())
        {
            g.setColour (pal::paintDim); g.setFont (bodyFont (11.5f));
            g.drawFittedText ("No track plugins linked. Put Vocals, Guitar, Bass, Drums or Keys on your tracks and check each one's ROLE: Mix Bus then shares the tone, "
                              "compression and level fixes out to the tracks that cause them.", rr.toNearestInt(), juce::Justification::topLeft, 6, 0.9f);
        }
    }

    // ---- left: the master bus chain
    if (! hasPlan)
    {
        g.setColour (pal::paintDim); g.setFont (bodyFont (12.5f));
        g.drawFittedText ("Play your whole song with nothing on the master bus except Mix Bus (last), then press PRESCRIBE. "
                          "Mix Bus will tell you which Castle Danger plugins to add, and in what order.", r.toNearestInt(), juce::Justification::centredLeft, 5);
        return;
    }
    g.setColour (pal::rustLight); g.setFont (tex::stencil (13.0f).withExtraKerningFactor (0.08f));
    g.drawText ("MASTER BUS", r.removeFromTop (17).toNearestInt(), juce::Justification::centredLeft);
    const int n = (int) steps.size() + 1;
    auto list = r.removeFromTop (juce::jmin (r.getHeight() - (onTracks.isEmpty() ? 0.0f : 40.0f), 38.0f * (float) n));
    const float rh = list.getHeight() / (float) n;
    for (int i = 0; i < n; ++i)
    {
        auto row = list.removeFromTop (rh).reduced (0, 2);
        const bool isMaster = i == n - 1;
        const auto* s = isMaster ? nullptr : &steps[(size_t) i];
        auto badge = row.removeFromLeft (row.getHeight()).reduced (3);
        g.setColour (isMaster ? pal::rust : pal::rustDeep); g.fillEllipse (badge);
        g.setColour (pal::paint); g.setFont (tex::stencil (badge.getHeight() * 0.6f));
        g.drawText (juce::String (i + 1), badge.toNearestInt(), juce::Justification::centred);
        row.removeFromLeft (8);
        juce::Colour col; juce::String txt;
        if (isMaster) { col = neo::good; txt = "YOU ARE HERE (LAST)"; }
        else if (MasterProcessor::isInternal (s->peerId)) { col = neo::good; txt = stage >= 2 ? "BUILT IN: SET" : "BUILT IN"; }
        else if (! s->linked) { col = pal::signalHot; txt = "NOT FOUND: ADD IT"; }
        else if (s->position < 0) { col = pal::hazard; txt = orderKnown ? "LINKED, NOT IN CHAIN?" : "LINKED: PLAY TO CHECK"; }
        else if (! s->orderOk) { col = pal::signalHot; txt = "LINKED: WRONG SPOT"; }
        else { col = neo::good; txt = stage >= 2 ? "LINKED: SET" : "LINKED: IN ORDER"; }
        auto head = row.removeFromTop (row.getHeight() * 0.55f);
        auto stat = head.removeFromRight (150);
        g.setColour (col); g.fillEllipse (stat.getX(), stat.getCentreY() - 4, 8, 8);
        g.setFont (ledFont (10.0f));
        g.drawFittedText (txt, stat.withTrimmedLeft (13).toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
        g.setColour (pal::paint); g.setFont (tex::stencil (15.5f).withExtraKerningFactor (0.06f));
        g.drawText (isMaster ? juce::String ("MIX BUS") : s->name.toUpperCase(), head.toNearestInt(), juce::Justification::bottomLeft);
        g.setColour (pal::paintDim); g.setFont (bodyFont (10.5f));
        g.drawFittedText (isMaster ? juce::String ("Measures the result; tone EQ (what the tracks can't fix) + safety limiter.") : s->role, row.toNearestInt(), juce::Justification::topLeft, 1, 0.75f);
    }
    if (! onTracks.isEmpty())
    {
        r.removeFromTop (2);
        g.setColour (pal::paint.withAlpha (0.8f)); g.setFont (bodyFont (10.5f));
        g.drawFittedText (onTracks.joinIntoString ("\n"), r.toNearestInt(), juce::Justification::topLeft, 3, 0.8f);
    }
}

void ChangeLog::setEntries (const std::vector<MasterProcessor::LogEntry>& entries, int width, const juce::String& emptyText)
{
    laid.clear();
    empty = emptyText;
    int y = 4;
    for (auto& e : entries)
    {
        Laid l; l.e = e;
        juce::AttributedString a;
        a.append (e.detail, bodyFont (12.0f), pal::paint.withAlpha (0.9f));
        a.setWordWrap (juce::AttributedString::byWord);
        l.body.createLayout (a, (float) width - 40.0f);
        l.bodyH = (int) std::ceil (l.body.getHeight());
        l.y = y; l.h = 8 + 18 + l.bodyH + 8;
        y += l.h;
        laid.push_back (std::move (l));
    }
    setSize (width, juce::jmax (y + 4, 40));
    repaint();
}

void ChangeLog::paint (juce::Graphics& g)
{
    if (laid.empty())
    {
        g.setColour (pal::paintDim); g.setFont (bodyFont (12.5f));
        g.drawFittedText (empty, getLocalBounds().reduced (10, 8), juce::Justification::topLeft, 3);
        return;
    }
    for (auto& l : laid)
    {
        auto r = juce::Rectangle<float> (0, (float) l.y, (float) getWidth(), (float) l.h);
        const auto c = l.e.confirmed ? neo::good : pal::hazard;
        auto lamp = juce::Rectangle<float> (8, 8).withCentre ({ 12, r.getY() + 17 });
        g.setColour (c); g.fillEllipse (lamp);
        auto in = r.withTrimmedLeft (26).withTrimmedRight (8).withTrimmedTop (8);
        auto head = in.removeFromTop (18);
        g.setColour (pal::signalHot); g.setFont (tex::stencil (13.5f).withExtraKerningFactor (0.08f));
        const auto tag = l.e.plugin.toUpperCase();
        const float tw = (float) juce::GlyphArrangement::getStringWidthInt (tex::stencil (13.5f).withExtraKerningFactor (0.08f), tag) + 12.0f;
        g.drawText (tag, head.removeFromLeft (tw).toNearestInt(), juce::Justification::centredLeft);
        g.setColour (pal::paint); g.setFont (tex::stencil (13.5f).withExtraKerningFactor (0.06f));
        g.drawFittedText (l.e.title, head.toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
        l.body.draw (g, in.removeFromTop ((float) l.bodyH));
        g.setColour (neo::text.withAlpha ((juce::uint8) 0x30)); g.drawHorizontalLine ((int) r.getBottom() - 1, 6, (float) getWidth() - 6);
    }
}

//==============================================================================
void FixInfo::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (pal::screen); g.fillRoundedRectangle (r, 4.0f);
    g.setColour (neo::edge); g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
    r = r.reduced (10, 8);

    // BEFORE -> AFTER
    auto top = r.removeFromTop (54);
    auto scoreCol = [] (int sc) { return sc < 0 ? pal::paintDim.withAlpha (0.4f) : (sc >= 80 ? neo::good : sc >= 60 ? pal::hazard : pal::signalHot); };
    auto half = top.getWidth() * 0.5f;
    auto bA = top.removeFromLeft (half), aA = top;
    for (int k = 0; k < 2; ++k)
    {
        auto a = k == 0 ? bA : aA;
        const int sc = k == 0 ? before : after;
        g.setColour (pal::paintDim); g.setFont (tex::plainBold (9.0f).withExtraKerningFactor (0.1f));
        g.drawText (k == 0 ? "MIX SCORE: YOURS" : "AFTER FIXES", a.removeFromTop (12).toNearestInt(), juce::Justification::centred);
        g.setColour (scoreCol (sc)); g.setFont (tex::stencil (36.0f));
        g.drawText (sc >= 0 ? juce::String (sc) : juce::String ("--"), a.toNearestInt(), juce::Justification::centred);
        if (sc >= 0) { g.setColour (pal::paintDim); g.setFont (tex::stencil (11.0f)); g.drawText ("/100", a.withTrimmedLeft (a.getWidth() * 0.68f).withTrimmedTop (a.getHeight() * 0.45f).toNearestInt(), juce::Justification::centredLeft); }
    }
    g.setColour (pal::paintDim); g.setFont (tex::stencil (22.0f));
    g.drawText (">", juce::Rectangle<float> (bA.getRight() - 10, bA.getY() + 12, 20, 40).toNearestInt(), juce::Justification::centred);

    r.removeFromTop (6);
    g.setColour (pal::paint.withAlpha (0.85f)); g.setFont (bodyFont (11.5f));
    g.drawFittedText (setFrom, r.removeFromTop (30).toNearestInt(), juce::Justification::topLeft, 2, 0.9f);

    // live meters
    g.setFont (ledFont (10.5f));
    auto meter = [&] (const juce::String& name, float v, const juce::String& txt)
    {
        auto row = r.removeFromTop (16);
        g.setColour (pal::paintDim); g.drawText (name, row.removeFromLeft (78).toNearestInt(), juce::Justification::centredLeft);
        auto bar = row.removeFromLeft (row.getWidth() - 52).reduced (0, 5);
        g.setColour (neo::panel); g.fillRect (bar);
        g.setColour (fixOn ? pal::signal : pal::paintDim.withAlpha (0.4f)); g.fillRect (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, v)));
        g.setColour (pal::paint); g.drawText (txt, row.toNearestInt(), juce::Justification::centredRight);
    };
    if (pluginMode)
        meter ("SAFETY LIM", limGr / 8.0f, "-" + juce::String (limGr, 1) + " dB");
    else
    {
        meter ("LIMITER", limGr / 8.0f, "-" + juce::String (limGr, 1) + " dB");
        meter ("PEAK TAMER", tameGr / 6.0f, "-" + juce::String (tameGr, 1) + " dB");
        meter ("LEVELER", std::abs (levDb) / 6.0f, (levDb >= 0 ? "+" : "") + juce::String (levDb, 1) + " dB");
    }

    if (! cantFix.isEmpty())
    {
        r.removeFromTop (6);
        g.setColour (pal::signalHot); g.setFont (tex::stencil (12.5f).withExtraKerningFactor (0.06f));
        g.drawText ("FIX THESE IN THE MIX", r.removeFromTop (16).toNearestInt(), juce::Justification::centredLeft);
        g.setColour (pal::paint.withAlpha (0.85f)); g.setFont (bodyFont (11.0f));
        g.drawFittedText ("- " + cantFix.joinIntoString ("\n- "), r.toNearestInt(), juce::Justification::topLeft, 8, 0.9f);
    }
}

//==============================================================================
void SoundsLike::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (pal::screen); g.fillRoundedRectangle (r, 4.0f);
    g.setColour (neo::edge); g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
    auto in = r.reduced (10, 6);
    if (! ready)
    {
        g.setColour (pal::paintDim.withAlpha (0.6f)); g.setFont (ledFont (13.0f));
        g.drawText ("WAITING FOR AUDIO...", in, juce::Justification::centredLeft);
        return;
    }
    auto top = in.removeFromTop (in.getHeight() * 0.58f);
    g.setColour (pal::hazard); g.setFont (tex::stencil (24.0f).withExtraKerningFactor (0.06f));
    g.drawFittedText (first.toUpperCase(), top.removeFromLeft (top.getWidth() * 0.62f).toNearestInt(), juce::Justification::centredLeft, 1, 0.6f);
    // confidence bar
    auto bar = top.withSizeKeepingCentre (top.getWidth(), 10.0f);
    g.setColour (neo::panel); g.fillRoundedRectangle (bar, 2.0f);
    g.setColour (pal::hazard.withAlpha (0.85f)); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.03f, 1.0f, p1)), 2.0f);
    g.setColour (pal::paint); g.setFont (ledFont (11.0f));
    g.drawText (juce::String (juce::roundToInt (p1 * 100.0f)) + "% SURE", top.withTrimmedBottom (top.getHeight() * 0.55f).toNearestInt(), juce::Justification::topRight);
    g.setColour (pal::paintDim); g.setFont (ledFont (11.5f));
    juce::String line = second.isNotEmpty() ? "GENRE GUESS  //  NEXT: " + second.toUpperCase() + " " + juce::String (juce::roundToInt (p2 * 100.0f)) + "%" : juce::String();
    if (locked) line = "COMPARING TO " + lockedName.toUpperCase() + " (YOUR PICK)";
    g.drawFittedText (line, in.toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
}

//==============================================================================
static constexpr float kChartRange = 9.0f;   // +-dB shown

void TonalChart::buildGrid()
{
    grid = juce::Image (juce::Image::ARGB, getWidth(), getHeight(), true);
    juce::Graphics g (grid);
    auto r = getLocalBounds().toFloat();
    g.setColour (pal::screen); g.fillRoundedRectangle (r, 4.0f);
    g.setColour (neo::edge); g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
}

void TonalChart::paint (juce::Graphics& g)
{
    if (! grid.isValid() || grid.getWidth() != getWidth()) buildGrid();
    g.drawImageAt (grid, 0, 0);
    auto r = getLocalBounds().toFloat().reduced (8.0f);
    auto labels = r.removeFromBottom (30.0f);
    auto axis = r.removeFromLeft (30.0f);
    const float cw = r.getWidth() / (float) mst::kNumBands;
    auto yFor = [&] (float d) { return r.getCentreY() - juce::jlimit (-kChartRange, kChartRange, d) / kChartRange * r.getHeight() * 0.5f; };

    // dB grid
    g.setFont (ledFont (10.0f));
    for (float d : { -6.0f, -3.0f, 0.0f, 3.0f, 6.0f })
    {
        const float y = yFor (d);
        g.setColour (d == 0.0f ? pal::paint.withAlpha (0.35f) : neo::text.withAlpha ((juce::uint8) 0x22));
        g.drawHorizontalLine ((int) y, r.getX(), r.getRight());
        g.setColour (pal::paintDim.withAlpha (0.7f));
        g.drawText (d == 0 ? juce::String ("0") : (d > 0 ? "+" : "") + juce::String ((int) d), axis.withY (y - 7).withHeight (14).toNearestInt(), juce::Justification::centredRight);
    }
    g.setColour (pal::paintDim.withAlpha (0.55f)); g.setFont (tex::plainBold (8.5f));
    g.drawText ("MORE", axis.withHeight (12).toNearestInt(), juce::Justification::centredLeft);
    g.drawText ("LESS", axis.withY (r.getBottom() - 12).withHeight (12).toNearestInt(), juce::Justification::centredLeft);

    // genre ranges: +-1 sd (dark rust) and +-2 sd (faint)
    for (int b = 0; b < mst::kNumBands; ++b)
    {
        const float x = r.getX() + cw * (float) b;
        auto col = juce::Rectangle<float> (x, r.getY(), cw, r.getHeight()).reduced (cw * 0.16f, 0);
        const float s = ready || sd[(size_t) b] > 0 ? sd[(size_t) b] : 2.5f;
        g.setColour (pal::rust.withAlpha (0.14f));
        g.fillRect (col.withTop (yFor (2 * s)).withBottom (yFor (-2 * s)));
        g.setColour (pal::rust.withAlpha (0.38f));
        g.fillRect (col.withTop (yFor (s)).withBottom (yFor (-s)));
        g.setColour (pal::rustLight.withAlpha (0.6f));
        g.drawHorizontalLine ((int) yFor (0), col.getX(), col.getRight());

        auto lab = labels.withX (x).withWidth (cw);
        g.setColour (pal::paint); g.setFont (tex::stencil (11.0f).withExtraKerningFactor (0.03f));
        g.drawFittedText (mst::bandDefs()[(size_t) b].label, lab.removeFromTop (15).toNearestInt(), juce::Justification::centred, 1, 0.6f);
        g.setColour (pal::paintDim.withAlpha (0.75f)); g.setFont (tex::plainBold (8.5f));
        g.drawFittedText (mst::bandDefs()[(size_t) b].range, lab.toNearestInt(), juce::Justification::centredTop, 1, 0.6f);
    }

    if (! ready)
    {
        g.setColour (pal::paintDim.withAlpha (0.7f)); g.setFont (ledFont (13.0f));
        g.drawText ("SHADED = WHERE " + genre.toUpperCase() + " RECORDS SIT.  PLAY YOUR MIX.", r.toNearestInt(), juce::Justification::centred);
        return;
    }

    // your mix: a glowing trace across the bands
    juce::Path trace;
    std::array<juce::Point<float>, mst::kNumBands> pts;
    for (int b = 0; b < mst::kNumBands; ++b)
    {
        pts[(size_t) b] = { r.getX() + cw * ((float) b + 0.5f), yFor (dev[(size_t) b]) };
        if (b == 0) trace.startNewSubPath (pts[0]); else trace.lineTo (pts[(size_t) b]);
    }
    g.setColour (pal::signalHot.withAlpha (0.18f)); g.strokePath (trace, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (pal::paint.withAlpha (0.8f)); g.strokePath (trace, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    for (int b = 0; b < mst::kNumBands; ++b)
    {
        const float z = dev[(size_t) b] / juce::jmax (0.1f, sd[(size_t) b]);
        const auto c = zColour (z);
        const auto p = pts[(size_t) b];
        juce::Path dot; dot.addEllipse (p.x - 5, p.y - 5, 10, 10);
        if (std::abs (z) >= 1.5f) juce::DropShadow (c.withAlpha (0.9f), 10, {}).drawForPath (g, dot);
        g.setColour (c); g.fillPath (dot);
        g.setColour (juce::Colours::black.withAlpha (0.7f)); g.strokePath (dot, juce::PathStrokeType (1.0f));
        if (std::abs (dev[(size_t) b]) > kChartRange)   // off the chart: arrow
        {
            juce::Path a; const float dir = dev[(size_t) b] > 0 ? -1.0f : 1.0f;
            a.addTriangle (p.x - 5, p.y + dir * 8, p.x + 5, p.y + dir * 8, p.x, p.y + dir * 15);
            g.fillPath (a);
        }
        g.setColour (c.withAlpha (std::abs (z) >= 1.5f ? 1.0f : 0.75f)); g.setFont (ledFont (10.5f));
        const float ty = juce::jlimit (r.getY() - 6.0f, r.getBottom() - 6.0f, dev[(size_t) b] >= 0 ? p.y - 20 : p.y + 8)
                         + (std::abs (dev[(size_t) b]) > kChartRange ? (dev[(size_t) b] > 0 ? 22.0f : -24.0f) : 0.0f);
        g.drawText ((dev[(size_t) b] >= 0 ? "+" : "") + juce::String (dev[(size_t) b], 1), juce::Rectangle<float> (p.x - cw * 0.5f, ty, cw, 12).toNearestInt(), juce::Justification::centred);
    }
}

//==============================================================================
void Vitals::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (pal::screen); g.fillRoundedRectangle (r, 4.0f);
    g.setColour (neo::edge); g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
    r = r.reduced (10, 6);
    const float rh = r.getHeight() / (float) std::max<size_t> (1, rows.size());
    for (auto& row : rows)
    {
        auto line = r.removeFromTop (rh);
        auto lab = line.removeFromLeft (128);
        auto val = line.removeFromRight (104);
        g.setColour (pal::paint); g.setFont (tex::stencil (13.0f).withExtraKerningFactor (0.08f));
        g.drawFittedText (row.label, lab.toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);

        auto track = line.reduced (6, 0).withSizeKeepingCentre (line.getWidth() - 12, 8);
        auto xFor = [&] (float v) { return track.getX() + juce::jlimit (0.0f, 1.0f, (v - row.lo) / (row.hi - row.lo)) * track.getWidth(); };
        g.setColour (neo::panel); g.fillRoundedRectangle (track, 3.0f);
        if (row.hasRange)
        {
            const float a = xFor (row.mean - 2 * row.sd), b = xFor (row.mean + 2 * row.sd);
            const float c = xFor (row.mean - row.sd), d = xFor (row.mean + row.sd);
            g.setColour (pal::rust.withAlpha (0.25f)); g.fillRect (juce::Rectangle<float> (a, track.getY(), b - a, track.getHeight()));
            g.setColour (pal::rust.withAlpha (0.65f)); g.fillRect (juce::Rectangle<float> (c, track.getY(), d - c, track.getHeight()));
            g.setColour (pal::rustLight); g.fillRect (xFor (row.mean) - 0.75f, track.getY() - 2, 1.5f, track.getHeight() + 4);
        }
        else
        {   // a hard limit line (true peak -1 dBTP)
            const float x = xFor (row.mean);
            g.setColour (pal::signal.withAlpha (0.35f)); g.fillRect (juce::Rectangle<float> (x, track.getY(), track.getRight() - x, track.getHeight()));
            g.setColour (pal::signalHot); g.fillRect (x - 0.75f, track.getY() - 3, 1.5f, track.getHeight() + 6);
        }
        // scale ticks
        g.setColour (pal::paintDim.withAlpha (0.35f));
        for (int i = 0; i <= 8; ++i) { const float x = track.getX() + track.getWidth() * (float) i / 8.0f; g.drawVerticalLine ((int) x, track.getBottom() + 2, track.getBottom() + 5); }

        if (row.ready)
        {
            const float x = xFor (row.v);
            const float z = row.hasRange ? (row.v - row.mean) / juce::jmax (1e-3f, row.sd) : (row.warn ? 3.0f : 0.0f);
            const auto c = zColour (z);
            juce::Path needle;
            needle.addTriangle (x - 6, track.getY() - 7, x + 6, track.getY() - 7, x, track.getY() + 3);
            needle.addRectangle (x - 1.0f, track.getY(), 2.0f, track.getHeight() + 3);
            g.setColour (juce::Colours::black.withAlpha (0.6f)); g.fillPath (needle, juce::AffineTransform::translation (1, 1.5f));
            g.setColour (c); g.fillPath (needle);
            g.setFont (ledFont (13.0f));
            g.drawText (row.value, val.toNearestInt(), juce::Justification::centredRight);
        }
        else
        {
            g.setColour (pal::paintDim.withAlpha (0.4f)); g.setFont (ledFont (13.0f));
            g.drawText ("--", val.toNearestInt(), juce::Justification::centredRight);
        }
    }
}

//==============================================================================
void ScorePanel::paint (juce::Graphics& g)
{
    // the mix score as a ring, like the reference: big number, the verdict under it, the tally below
    auto r = getLocalBounds().toFloat();
    auto ringArea = r.removeFromTop (r.getHeight() - 40.0f);
    const float v = ready ? (float) score / 100.0f : 0.0f;
    const auto c1 = ! ready ? neo::textFaint : score >= 80 ? neo::good : score >= 60 ? neo::amber : neo::magenta;
    const auto c0 = ! ready ? neo::textFaint : score >= 60 ? neo::teal : neo::purple;
    const juce::String verdict = ! ready ? "LISTENING" : score >= 85 ? "VERY GOOD" : score >= 70 ? "GOOD" : score >= 50 ? "GETTING THERE" : "NEEDS WORK";
    neo::drawRing (g, ringArea.reduced (6.0f), v, c0, c1, ready ? juce::String (score) : juce::String ("--"), "MIX SCORE");
    g.setColour (c1); g.setFont (neo::caps (12.0f));
    g.drawText (verdict, ringArea.removeFromBottom (24.0f).toNearestInt(), juce::Justification::centred);
    auto tal = r.reduced (4.0f, 8.0f);
    g.setFont (neo::caps (10.5f, false));
    auto tally = [&] (juce::Rectangle<float> cell, int n, const juce::String& what, juce::Colour c)
    {
        neo::drawLamp (g, { cell.getX() + 6.0f, cell.getCentreY() }, 3.0f, c, true);
        g.setColour (neo::text);
        g.drawText (juce::String (n) + " " + what, cell.withTrimmedLeft (14.0f).toNearestInt(), juce::Justification::centredLeft);
    };
    if (ready)
    {
        const float w = tal.getWidth() / 3.0f;
        tally (tal.removeFromLeft (w), fixes, "FIX", sevColour (mst::Sev::fix));
        tally (tal.removeFromLeft (w), checks, "CHECK", sevColour (mst::Sev::check));
        tally (tal, goods, "GOOD", sevColour (mst::Sev::good));
    }
    else
    {
        g.setColour (neo::textDim);
        g.drawText ("PLAY YOUR SONG", tal.toNearestInt(), juce::Justification::centred);
    }
    if (saved)
    {
        g.setColour (neo::amber); g.setFont (neo::caps (8.5f));
        g.drawText ("SAVED WITH PROJECT", getLocalBounds().withHeight (14), juce::Justification::centredRight);
    }
    juce::ignoreUnused (genre);
}

//==============================================================================
void VerdictList::setItems (const std::vector<mst::Suggestion>& items, int width)
{
    laid.clear();
    const float textW = (float) width - 34.0f;
    int y = 4;
    for (auto& s : items)
    {
        Laid l; l.s = s;
        juce::AttributedString body;
        body.append (s.body, bodyFont (12.5f), pal::paint.withAlpha (0.92f));
        body.setWordWrap (juce::AttributedString::byWord);
        l.body.createLayout (body, textW);
        l.bodyH = (int) std::ceil (l.body.getHeight());
        if (s.plugin.isNotEmpty())
        {
            juce::AttributedString tip;
            tip.append (s.plugin + "  ", tex::stencil (13.0f).withExtraKerningFactor (0.06f), pal::signalHot);
            tip.append (s.tip, tex::plainBold (12.0f), pal::rustLight.brighter (0.25f));
            tip.setWordWrap (juce::AttributedString::byWord);
            l.tip.createLayout (tip, textW - 12.0f);
            l.tipH = (int) std::ceil (l.tip.getHeight()) + 8;
        }
        l.y = y;
        l.h = 8 + 18 + l.bodyH + (l.tipH > 0 ? l.tipH + 4 : 0) + 8;
        y += l.h;
        laid.push_back (std::move (l));
    }
    setSize (width, y + 4);
    repaint();
}

void VerdictList::paint (juce::Graphics& g)
{
    for (auto& l : laid)
    {
        auto r = juce::Rectangle<float> (0, (float) l.y, (float) getWidth(), (float) l.h);
        const auto c = sevColour (l.s.sev);
        // lamp
        auto lamp = juce::Rectangle<float> (10, 10).withCentre ({ 11, r.getY() + 17 });
        juce::Path lp; lp.addEllipse (lamp);
        if (l.s.sev == mst::Sev::fix || l.s.sev == mst::Sev::check) juce::DropShadow (c.withAlpha (0.8f), 8, {}).drawForPath (g, lp);
        g.setColour (c); g.fillPath (lp);
        g.setColour (juce::Colours::black.withAlpha (0.6f)); g.strokePath (lp, juce::PathStrokeType (1.0f));

        auto in = r.withTrimmedLeft (24).withTrimmedRight (6).withTrimmedTop (8);
        auto head = in.removeFromTop (18);
        g.setColour (pal::paintDim.withAlpha (0.7f)); g.setFont (tex::plainBold (8.5f).withExtraKerningFactor (0.08f));
        g.drawText (l.s.area, head.toNearestInt(), juce::Justification::centredRight);
        g.setColour (l.s.sev == mst::Sev::good || l.s.sev == mst::Sev::info ? pal::paint : c);
        g.setFont (tex::stencil (15.0f).withExtraKerningFactor (0.06f));
        g.drawFittedText (l.s.title, head.withTrimmedRight (head.getWidth() * 0.3f).toNearestInt(), juce::Justification::centredLeft, 1, 0.65f);

        l.body.draw (g, in.removeFromTop ((float) l.bodyH));
        if (l.tipH > 0)
        {
            in.removeFromTop (4);
            auto t = in.removeFromTop ((float) l.tipH);
            g.setColour (neo::panel); g.fillRoundedRectangle (t, 3.0f);
            g.setColour (pal::rust.withAlpha (0.7f)); g.fillRect (t.withWidth (3.0f));
            l.tip.draw (g, t.reduced (8, 4));
        }
        g.setColour (neo::text.withAlpha ((juce::uint8) 0x30));
        g.drawHorizontalLine ((int) r.getBottom() - 1, 6, (float) getWidth() - 6);
    }
}

//==============================================================================
void PilotLamp::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (4.0f);
    const auto c = r.getCentre();
    const float R = std::min (r.getWidth(), r.getHeight()) * 0.5f;
    const float lit = juce::jlimit (0.0f, 1.0f, 0.2f + heat * 0.8f);

    g.setColour (juce::Colours::black.withAlpha (0.6f)); g.fillEllipse (r.translated (2.0f, 3.0f));
    g.setGradientFill (juce::ColourGradient (neo::textDim, c.x - R * 0.6f, c.y - R * 0.7f, neo::panel, c.x + R, c.y + R, true));
    g.fillEllipse (r);
    g.setColour (neo::well);
    for (int i = 0; i < 40; ++i)
    {
        const float a = (float) i / 40.0f * juce::MathConstants<float>::twoPi;
        g.drawLine (c.x + std::cos (a) * R * 0.9f, c.y + std::sin (a) * R * 0.9f, c.x + std::cos (a) * R, c.y + std::sin (a) * R, 1.0f);
    }
    g.setColour (pal::rust.withAlpha (0.6f)); g.drawEllipse (r.reduced (1.0f), 1.5f);

    const float jr = R * 0.66f;
    const juce::Rectangle<float> jewel (c.x - jr, c.y - jr, jr * 2, jr * 2);
    juce::Path jp; jp.addEllipse (jewel);
    if (lit > 0.4f) juce::DropShadow (neo::cyan.withAlpha (0.9f * (lit - 0.35f)), (int) (R * 0.9f), {}).drawForPath (g, jp);
    g.setGradientFill (juce::ColourGradient (neo::text.interpolatedWith (neo::edge, 1.0f - lit), c.x - jr * 0.25f, c.y - jr * 0.3f,
                                             neo::well, c.x + jr, c.y + jr, true));
    g.fillPath (jp);
    juce::Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (jp);
    g.setColour (juce::Colours::black.withAlpha (0.28f));
    for (int i = 0; i < 8; ++i)
    {
        const float a = (float) i / 8.0f * juce::MathConstants<float>::twoPi + 0.2f;
        g.drawLine (c.x + std::cos (a) * jr * 0.38f, c.y + std::sin (a) * jr * 0.38f, c.x + std::cos (a) * jr, c.y + std::sin (a) * jr, 1.0f);
    }
    juce::Path oct; oct.addPolygon (c, 8, jr * 0.4f, 0.2f);
    g.strokePath (oct, juce::PathStrokeType (1.0f));
    g.setColour (juce::Colours::white.withAlpha (0.35f + 0.3f * lit));
    g.fillEllipse (c.x - jr * 0.55f, c.y - jr * 0.6f, jr * 0.45f, jr * 0.3f);
}

//==============================================================================
MasterDialog::MasterDialog (const juce::String& t, const juce::String& m, juce::StringArray names, std::function<void (int)> cb)
    : title (t), message (m), onClose (std::move (cb))
{
    setWantsKeyboardFocus (true);
    for (int i = 0; i < names.size(); ++i)
    {
        auto* b = buttons.add (new juce::TextButton (names[i]));
        b->onClick = [this, i] { finish (i); };
        addAndMakeVisible (b);
    }
}

void MasterDialog::parentHierarchyChanged()
{
    if (isShowing())
        juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<MasterDialog> (this)] { if (sp != nullptr) sp->grabKeyboardFocus(); });
}

void MasterDialog::finish (int index)
{
    if (onClose == nullptr) return;
    auto cb = std::move (onClose);
    onClose = nullptr;
    cb (index);
}

bool MasterDialog::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::returnKey) { finish (0); return true; }
    if (k == juce::KeyPress::escapeKey) { finish ((int) buttons.size() - 1); return true; }
    return true;
}

void MasterDialog::resized()
{
    const bool big = message.length() > 220 || buttons.size() > 2;
    panel = getLocalBounds().withSizeKeepingCentre (big ? 560 : 460, big ? 230 : 200);
    auto r = panel.reduced (22);
    auto row = r.removeFromBottom (28);
    const int bw = buttons.size() > 2 ? 136 : 100;
    for (int i = (int) buttons.size() - 1; i >= 0; --i) { buttons[i]->setBounds (row.removeFromRight (bw)); row.removeFromRight (8); }
}

void MasterDialog::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.72f));
    auto p = panel.toFloat();
    g.setColour (neo::panel); g.fillRect (p);
    g.setGradientFill (juce::ColourGradient (pal::rustDeep.withAlpha (0.5f), p.getX(), p.getY(), juce::Colours::transparentBlack, p.getX(), p.getY() + p.getHeight() * 0.6f, false));
    g.fillRect (p);
    g.setColour (pal::rust); g.drawRect (p, 2.0f);
    g.setColour (juce::Colours::black.withAlpha (0.6f)); g.drawRect (p.reduced (2.0f), 1.0f);
    for (auto pt : { juce::Point<float> (p.getX() + 8, p.getY() + 8), { p.getRight() - 8, p.getY() + 8 }, { p.getX() + 8, p.getBottom() - 8 }, { p.getRight() - 8, p.getBottom() - 8 } })
    {
        g.setColour (neo::textDim); g.fillEllipse (pt.x - 3, pt.y - 3, 6, 6);
        g.setColour (pal::rust.withAlpha (0.6f)); g.drawEllipse (pt.x - 3, pt.y - 3, 6, 6, 1.0f);
    }
    auto r = panel.reduced (22);
    g.setColour (pal::signalHot); g.setFont (tex::stencil (19.0f).withExtraKerningFactor (0.1f));
    g.drawText (title, r.removeFromTop (30), juce::Justification::centredLeft);
    g.setColour (pal::paint); g.setFont (tex::plainBold (13.0f));
    g.drawFittedText (message, r.withTrimmedBottom (36), juce::Justification::topLeft, 12);
}

//==============================================================================
MasterEditor::MasterEditor (MasterProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (lamp);
    lamp.setInterceptsMouseClicks (false, false);

    listenButton.setTooltip ("While LISTEN is on, Mix Bus analyses everything that plays through it. Turn it off to freeze the report (you can automate it to analyse just one section).");
    addAndMakeVisible (listenButton);
    listenAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "listen", listenButton);
    resetButton.setTooltip ("Start again: forget everything heard so far. With a prescription in place it asks whether to start over from scratch "
                            "(plugins back to neutral) or just measure again.");
    resetButton.onClick = [this]
    {
        if (proc.getChainStage() == 0) { proc.resetAnalysis(); reportAfter = false; reportSel.setIndex (0); lastSnap = -1; setPage (0); return; }
        juce::Component::SafePointer<MasterEditor> safe (this);
        dialog = std::make_unique<MasterDialog> ("RESET",
            "START OVER: every Mix System plugin goes back to neutral and the prescription is cleared, so you begin again at LISTEN.\n\n"
            "MEASURE AGAIN: your settings stay; Mix Bus just forgets what it heard, so the next play-through scores the result (and REFINE works from it).",
            juce::StringArray { "START OVER", "MEASURE AGAIN", "CANCEL" }, [safe] (int i)
            {
                juce::MessageManager::callAsync ([safe, i]
                {
                    if (safe == nullptr) return;
                    safe->dialog.reset();
                    if (i == 0) safe->startOverNow();
                    else if (i == 1) { safe->proc.resetAnalysis(); safe->lastSnap = -1; }
                });
            });
        addAndMakeVisible (*dialog);
        dialog->setBounds (getLocalBounds());
    };
    profilesButton.setTooltip ("Genre profiles: import an updated profile pack, open the profiles folder, or go back to the factory profiles. (Hold SHIFT for the admin tools.)");
    profilesButton.onClick = [this] { showProfilesMenu(); };
    copyButton.setTooltip ("Copy the whole report as text, to paste into notes or send to someone.");
    copyButton.onClick = [this] { copyReport(); };
    diagButton.setTooltip ("Save one text file with the report, the prescription, the change log and every linked plugin's settings and measurements: "
                           "everything needed to fine-tune the system.");
    diagButton.onClick = [this] { exportDiagnostics(); };
    addAndMakeVisible (diagButton);
    for (auto* b : { &resetButton, &profilesButton }) addAndMakeVisible (*b);

    genreBar.setTooltip ("Which genre to compare your mix with. AUTO picks the closest match for you; the yellow lamp shows what your mix sounds like.");
    genreBar.onPick = [this] (const juce::String& id)
    {
        if (id == "__mine" || proc.getLibrary().isCustom (id)) { showMyProfilesMenu(); return; }
        proc.setGenreChoice (id); refreshGenres(); lastSnap = -1;
    };
    addAndMakeVisible (genreBar);
    addAndMakeVisible (soundsLike);
    soundsLike.setInterceptsMouseClicks (false, false);

    stepBar.setTooltip ("The way through: listen to your song, read the report, then Mix Bus prescribes your plugins, sets them and fine-tunes. "
                        "Click any step you've reached to look at it again.");
    stepBar.onPick = [this] (int i)
    {
        if (i <= 1) { setPage (0); return; }
        if (proc.getChainStage() == 0) { runNextButton(); return; }   // PRESCRIPTION before there is one = PRESCRIBE
        setPage (1);
    };
    addAndMakeVisible (stepBar);
    reportSel.setTooltip ("Report on your mix as it comes in, or on what comes out after the fixes.");
    reportSel.onChange = [this] (int i) { reportAfter = i == 1; lastSnap = -1; };
    addAndMakeVisible (reportSel);

    // ---- ANALYZE page
    for (auto* c : std::initializer_list<juce::Component*> { &chart, &vitals, &score })
        c->setInterceptsMouseClicks (false, false);
    viewport.setViewedComponent (&verdict, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (10);
    analyzeComps = { &chart, &vitals, &score, &viewport, &copyButton };
    for (auto* c : analyzeComps) addChildComponent (*c);

    // ---- FIX IT page
    autoFixButton.setName ("autofix");
    autoFixButton.setTooltip ("Sets every fix below from what Mix Bus heard, aiming at the genre. Play the whole song first. Press it again after another play-through to fine-tune the loudness.");
    autoFixButton.onClick = [this] { if (proc.isPluginMode()) runChainButton(); else runAutoFix(); };
    fixOnButton.setTooltip ("Turns all the fixes on or off. Flip it to compare with your original mix.");
    fixOnAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "fixOn", fixOnButton);
    matchButton.setTooltip ("Plays the fixed version back at the same loudness as your mix, so you judge the tone and punch, not just 'louder'. Turn it off before you bounce!");
    matchAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "match", matchButton);
    amountKnob = &makeKnob ("amount", "AMOUNT", "How much of the EQ, leveler, peak tamer and width moves to use. 100 = as set.");

    auto& eqS = makeSection (MasterProcessor::secEq, "eqOn", "Tone match EQ on/off.");
    eqS.why.setText ("", juce::dontSendNotification);
    for (int b = 0; b < mst::kNumBands; ++b)
    {
        auto sl = std::make_unique<juce::Slider> (juce::Slider::LinearVertical, juce::Slider::TextBoxBelow);
        sl->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 54, 16);
        sl->setTooltip (juce::String (mst::bandDefs()[(size_t) b].label) + " (" + mst::bandDefs()[(size_t) b].range + " Hz). Yellow arrows: what AUTO FIX chose. Drag to override, double-click for 0 dB.");
        sl->setDoubleClickReturnValue (true, 0.0);
        sl->getProperties().set ("neutral", 0.0);
        eqAtts[(size_t) b] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, "eq" + juce::String (b), *sl);
        sl->textFromValueFunction = [] (double v) { return (v > 0 ? "+" : "") + juce::String (v, 1); };
        addChildComponent (*sl);
        fixComps.push_back (sl.get());
        eqSliders[(size_t) b] = std::move (sl);
    }

    makeSection (MasterProcessor::secDyn, "dynOn", "Leveler + peak tamer on/off.");
    levelerKnob = &makeKnob ("leveler", "LEVELER", "Rides the level slowly: lifts quiet sections toward the song's average, turns sudden loud entrances down. For big level swings between verse and chorus.");
    tameKnob = &makeKnob ("glue", "TAME PEAKS", "Look-ahead limiting of the peaks (usually kick and snare) that stick out of the mix. The threshold follows the music. Lowers PLR so the mix can get louder without sounding squashed.");

    makeSection (MasterProcessor::secStereo, "stereoOn", "Stereo fixes on/off.");
    widthKnob = &makeKnob ("width", "WIDTH", "Width above 120 Hz. 100 = unchanged. The low end is never widened.");
    widthKnob->slider.getProperties().set ("neutral", 100.0);
    bassMonoButton.setTooltip ("Makes everything below 120 Hz mono, so kick and bass sit dead centre.");
    bassMonoAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "bassMono", bassMonoButton);

    makeSection (MasterProcessor::secHum, "humOn", "Hum notches on/off.");
    humSel = std::make_unique<Selector> (p.apvts.getParameter ("humHz"), juce::StringArray { "50 Hz", "60 Hz" }, 15.0f);
    humSel->setTooltip ("Mains hum is 60 Hz in North America, 50 Hz in most of the rest of the world. AUTO FIX picks the one it heard.");

    makeSection (MasterProcessor::secLoud, "loudOn", "Loudness + limiter on/off.");
    gainKnob = &makeKnob ("gain", "GAIN", "How hard the mix is pushed into the true-peak limiter. AUTO FIX aims for the genre's loudness.");
    gainKnob->slider.getProperties().set ("neutral", 0.0);
    ceilSel = std::make_unique<Selector> (p.apvts.getParameter ("ceiling"), juce::StringArray { "-1.0", "-2.0", "-0.3", "-6.0" }, 14.0f);
    ceilSel->setTooltip ("True-peak ceiling. -1.0 dBTP: streaming (Spotify, Apple Music, YouTube). -2.0: extra safe for MP3/AAC. -0.3: CD / download masters. -6.0: headroom for a separate mastering step.");
    outSel = std::make_unique<Selector> (p.apvts.getParameter ("headroom"), juce::StringArray { "-6 dB", "-1 dB" }, 14.0f);
    outSel->setTooltip ("OUTPUT TARGET. -6 dB: peaks held under -6 dB with no loudness push, leaving headroom for a separate mastering step. "
                        "-1 dB: a finished master, as loud as your genre, peaks at -1 dBTP for streaming.");
    outSel->onChange = [this] (int) { proc.outputTargetChanged(); refreshNow(); };
    addChildComponent (*outSel);
    outLabel.setText ("OUTPUT", juce::dontSendNotification);
    outLabel.setFont (tex::stencil (14.0f).withExtraKerningFactor (0.1f));
    outLabel.setColour (juce::Label::textColourId, pal::paint);
    outLabel.setTooltip (outSel->getTooltip());
    addChildComponent (outLabel);

    for (auto* c : std::initializer_list<juce::Component*> { &autoFixButton, &fixOnButton, &matchButton, &bassMonoButton, humSel.get(), ceilSel.get(), &fixInfo })
    {
        addChildComponent (*c);
        fixComps.push_back (c);
    }
    fixInfo.setInterceptsMouseClicks (false, false);
    for (auto& k : knobs) { fixComps.push_back (&k->slider); fixComps.push_back (&k->label); }
    for (auto& sct : sections) { fixComps.push_back (&sct->on); fixComps.push_back (&sct->autoBtn); fixComps.push_back (&sct->why); }

    // ---- MY PLUGINS first; The Master's own built-in fixes are the alternative
    builtInButton.setTooltip ("No Castle Danger plugins on the bus? Mix Bus can fix the mix itself with its own built-in EQ, dynamics, stereo, hum and loudness tools.");
    builtInButton.onClick = [this]
    {
        proc.setPluginMode (! proc.isPluginMode());
        lastSnap = -1; lastChainSig = -1; updateVisibility(); buildBackdrop(); repaint();
    };
    addChildComponent (builtInButton);
    nextButton.setName ("autofix");   // the hot, glowing style: the way forward
    nextButton.setTooltip ("Go to the fix: Mix Bus prescribes your Castle Danger plugins right away, then sets them for you.");
    nextButton.onClick = [this] { runNextButton(); };
    addAndMakeVisible (nextButton);
    stepList.setInterceptsMouseClicks (false, false);
    newRxButton.setTooltip ("Start over after big changes to the mix: every Mix System plugin goes back to neutral, then play the song and press PRESCRIBE. "
                            "(For plugins you've added or removed, the main button says UPDATE: no need to start over.)");
    newRxButton.onClick = [this] { startOverNow(); };
    chainView.setInterceptsMouseClicks (false, true);   // the YOUR TRACKS list scrolls
    logViewport.setViewedComponent (&changeLog, false);
    logViewport.setScrollBarsShown (true, false);
    logViewport.setScrollBarThickness (10);
    chainComps = { &chainView, &logViewport, &newRxButton, &stepList };
    for (auto* c : chainComps) addChildComponent (*c);

    addChildComponent (updateBadge);
    updateBadge.setFont (tex::stencil (13.0f));
    refreshGenres();
    for (auto* b : { &navAnalyze, &navMix })
    {
        b->setClickingTogglesState (false);
        b->getProperties().set ("accent", (juce::int64) neo::cyan.getARGB());
        addAndMakeVisible (*b);
    }
    navAnalyze.setTooltip ("What Mix Bus hears: the score, the tone against your reference, the vitals and the report.");
    navMix.setTooltip ("The mix: the steps, Mix Bus's own stages, the prescription for every track, and what changed.");
    navAnalyze.onClick = [this] { setPage (0); };
    navMix.onClick = [this] { if (proc.getChainStage() == 0) runNextButton(); else setPage (1); };
    nextButton.getProperties().set ("primary", true);
    newRxButton.getProperties().set ("danger", true);
    addAndMakeVisible (overlord);
    addChildComponent (stages);
    overlord.stopButton.onClick = [this] { proc.sendOverlordAction ("stop"); };
    overlord.approveButton.onClick = [this] { proc.sendOverlordAction ("approve"); };
    setSize (1400, 880);
    setPage (0);
    refreshNow();
    startTimerHz (15);
}

MasterEditor::~MasterEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

MasterEditor::Knob& MasterEditor::makeKnob (const juce::String& id, const juce::String& text, const juce::String& tip)
{
    auto k = std::make_unique<Knob>();
    k->label.setText (text, juce::dontSendNotification);
    k->label.setJustificationType (juce::Justification::centred);
    k->label.setFont (tex::stencil (14.0f).withExtraKerningFactor (0.08f));
    k->label.setColour (juce::Label::textColourId, pal::paint);
    k->label.setMinimumHorizontalScale (0.6f);
    k->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 17);
    k->slider.setMouseDragSensitivity (220);
    k->slider.setTooltip (tip);
    k->att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, k->slider);
    auto* prm = proc.apvts.getParameter (id);
    k->slider.setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
    addChildComponent (k->slider);
    addChildComponent (k->label);
    knobs.push_back (std::move (k));
    return *knobs.back();
}

void MasterEditor::placeKnob (Knob& k, juce::Rectangle<int> cell)
{
    k.label.setBounds (cell.removeFromTop (18));
    k.slider.setBounds (cell);
}

MasterEditor::FixSection& MasterEditor::makeSection (MasterProcessor::Section id, const juce::String& onParam, const juce::String& tip)
{
    auto sct = std::make_unique<FixSection>();
    sct->id = id;
    sct->on.setTooltip (tip);
    sct->onAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, onParam, sct->on);
    sct->autoBtn.setTooltip ("Yellow = you've changed this section. Click to put it back to what AUTO FIX chose.");
    sct->autoBtn.onClick = [this, id] { proc.revertToAuto (id); };
    sct->why.setFont (bodyFont (11.5f));
    sct->why.setColour (juce::Label::textColourId, pal::paintDim);
    sct->why.setJustificationType (juce::Justification::topLeft);
    sct->why.setMinimumHorizontalScale (1.0f);
    sct->why.setInterceptsMouseClicks (false, false);
    for (auto* c : std::initializer_list<juce::Component*> { &sct->on, &sct->autoBtn, &sct->why }) addChildComponent (*c);
    sections.push_back (std::move (sct));
    return *sections.back();
}

void MasterEditor::setPage (int pg)
{
    page = pg;
    stepBar.page = pg;
    updateSteps();
    updateVisibility();
    buildBackdrop();
    repaint();
}

void MasterEditor::updateVisibility()
{
    if (! proc.isPluginMode()) proc.setPluginMode (true);   // built-in fixes are retired: the plugins do the work
    const bool chainMode = true;
    for (auto* c : analyzeComps) c->setVisible (page == 0);
    for (auto* c : fixComps) c->setVisible (page == 1 && ! chainMode);
    for (auto* c : chainComps) c->setVisible (page == 1 && chainMode);
    reportSel.setVisible (page == 0);
    fixInfo.pluginMode = chainMode;
    builtInButton.setVisible (false);
    diagButton.setBounds (page == 0 ? juce::Rectangle<int> (mainArea.getRight() - 334, 656, 176, 26) : juce::Rectangle<int> (mainArea.getRight() - 196, 664, 180, 26));
    copyButton.setBounds (mainArea.getRight() - 150, 656, 134, 26);
    autoFixButton.setVisible (false);   // the one button up top does every step now
    outSel->setVisible (page == 1);
    outLabel.setVisible (page == 1);
    fixInfo.setVisible (false);
    stepList.setVisible (false);         // the next step is in the OVERLORD column
    stages.setVisible (page == 1);
    navAnalyze.setToggleState (page == 0, juce::dontSendNotification);
    navMix.setToggleState (page == 1, juce::dontSendNotification);
    newRxButton.setVisible (page == 1 && chainMode && proc.getChainStage() >= 1);
    lastOutdated = proc.chainOutdated();
    updateSteps();
    nextButton.setTooltip (page == 0 ? juce::String ("The next step. After you've played the song: PRESCRIBE, where Mix Bus writes the prescription for your Castle Danger plugins.")
                         : lastOutdated ? "You've added or removed plugins on your tracks since the prescription. UPDATE plans them in from the same analysis"
                                             + juce::String (proc.getChainStage() >= 2 ? " and sends the new settings." : ".")
                                           : juce::String ("Does the next step: PRESCRIBE, then APPLY, then REFINE. After you fine-tune a plugin by ear it says POLISH: "
                                                           "Mix Bus keeps your moves and plans the rest around them."));
}

juce::String MasterEditor::chainButtonText() const
{
    const int st = proc.getChainStage();
    if (st == 0) return "PRESCRIBE";
    if (proc.chainOutdated()) return "UPDATE";
    if (st >= 2 && ! proc.fineTuning().empty()) return "POLISH";
    return st == 1 ? "APPLY" : "REFINE";
}

void MasterEditor::startOverNow()
{
    proc.startOver();
    lastChainSig = -1; lastSnap = -1; lastLinkVersion = -1;
    reportAfter = false; reportSel.setIndex (0);
    changeLog.setEntries (proc.getLog(), logViewport.getWidth() - 12, "Nothing changed yet.");
    setPage (0);
    showMessage ("STARTING OVER", "Every Mix System plugin is back to neutral and the prescription is cleared, so Mix Bus hears your mix as it really is. "
                                  "Play the song from the top (the whole song is best), then press PRESCRIBE.");
}

void MasterEditor::updateSteps()
{
    const int stage = proc.getChainStage();
    bool fromSaved = false;
    const auto heard = proc.getDisplayFeatures (fromSaved);
    bool allLinked = stage >= 1;
    if (stage == 1) for (auto& st : proc.chainStatus()) allLinked = allLinked && st.linked;
    const bool tuned = stage >= 2 && ! proc.fineTuning().empty();
    const int now = stage == 0 ? (heard.valid && heard.seconds >= 20.0 ? 1 : 0) : stage == 1 ? (allLinked ? 3 : 2) : (tuned ? 5 : 4);
    const int open = stage == 0 ? 2 : (stage == 1 ? 4 : 5);
    juce::String label;
    if (page == 0) label = stage == 0 && now == 0 ? "PLAY YOUR SONG" : "PRESCRIBE  >";
    else label = chainButtonText();
    if (stepBar.now != now || stepBar.open != open || stepBar.page != page) { stepBar.now = now; stepBar.open = open; stepBar.page = page; stepBar.repaint(); }
    if (nextButton.getButtonText() != label) nextButton.setButtonText (label);
}

void MasterEditor::runNextButton()
{
    if (page == 1) { runChainButton(); return; }
    const int stage = proc.getChainStage();
    bool fromSaved = false;
    const auto heard = proc.getDisplayFeatures (fromSaved);
    if (stage == 0 && ! (heard.valid && heard.seconds >= 20.0))
    {
        showMessage ("PLAY YOUR SONG", "Put its track plugin on every track first (Vocals, Guitar, Bass, Drums or Keys; each sets its ROLE from the track name, check it), so it listens along. Then press RESET and play your song "
                                       "from the top (the whole song is best). The report fills in as it plays; "
                                       "after 20 seconds this button says PRESCRIBE.");
        return;
    }
    setPage (1);
    if (stage == 0 && ! proc.isWaitingForServants())
    {
        juce::Component::SafePointer<MasterEditor> safe (this);
        proc.requestPrescribe ([safe] (const juce::String& e)
        {
            if (safe == nullptr) return;
            if (e.isNotEmpty()) { safe->showMessage ("NOT YET", e); if (safe->proc.getChainStage() == 0) safe->setPage (0); }
            safe->lastSnap = -1; safe->lastChainSig = -1; safe->updateVisibility();
        });
    }
    refreshNow();
}

void MasterEditor::runChainButton()
{
    juce::String err;
    const int stage = proc.getChainStage();
    if (stage == 0)
    {
        if (proc.isWaitingForServants()) return;
        juce::Component::SafePointer<MasterEditor> safe (this);
        proc.requestPrescribe ([safe] (const juce::String& e)   // the listening Servants finish first
        {
            if (safe == nullptr) return;
            if (e.isNotEmpty()) safe->showMessage ("NOT YET", e);
            safe->lastSnap = -1; safe->lastChainSig = -1;
        });
        return;
    }
    if (proc.chainOutdated())
    {
        if (proc.isWaitingForServants()) return;
        juce::Component::SafePointer<MasterEditor> safe (this);
        proc.requestUpdate ([safe, stage] (const juce::String& e)
        {
            if (safe == nullptr) return;
            if (e.isNotEmpty()) safe->showMessage ("NOT YET", e);
            else if (stage >= 2) { safe->reportAfter = true; safe->reportSel.setIndex (1); }
            safe->lastSnap = -1; safe->lastChainSig = -1; safe->updateVisibility();
        });
        return;
    }
    if (stage >= 2 && ! proc.fineTuning().empty())
    {
        if (proc.isWaitingForServants()) return;
        juce::Component::SafePointer<MasterEditor> safe (this);
        proc.requestPolish ([safe] (const juce::String& e)
        {
            if (safe == nullptr) return;
            if (e.isNotEmpty()) safe->showMessage ("NOT YET", e);
            else { safe->reportAfter = true; safe->reportSel.setIndex (1); }
            safe->lastSnap = -1; safe->lastChainSig = -1; safe->lastLinkVersion = -1; safe->updateVisibility();
        });
        return;
    }
    if (stage == 1) err = proc.applyChain();
    else err = proc.refineChain();
    if (err.isNotEmpty()) { showMessage ("NOT YET", err); return; }
    if (stage >= 1) { reportAfter = true; reportSel.setIndex (1); }
    lastSnap = -1; lastChainSig = -1;
}

void MasterEditor::runAutoFix()
{
    const auto err = proc.applyAutoFix();
    if (err.isNotEmpty()) { showMessage ("NOT YET", err); return; }
    reportAfter = true;
    reportSel.setIndex (1);
    lastSnap = -1;
}

void MasterEditor::resized()
{
    for (auto& bc : backdropCache) bc = {};
    const int W = getWidth(), H = getHeight();
    headerArea = { 0, 0, W, 76 };
    sidebarArea = { 12, 88, 160, H - 100 };
    rightArea = { W - 312, 88, 300, H - 100 };
    mainArea = { sidebarArea.getRight() + 12, 88, rightArea.getX() - sidebarArea.getRight() - 24, H - 100 };
    const int mx = mainArea.getX(), mw = mainArea.getWidth(), mr = mainArea.getRight();

    // header: logo left, ANALYSIS controls right
    lamp.setBounds (0, 0, 0, 0);
    logoArea  = { 26, 12, 330, 52 };
    crestArea = { W - 70, 16, 44, 44 };
    badgeArea = { W - 310, 14, 236, 48 };
    updateBadge.setBounds (badgeArea.getX(), badgeArea.getBottom() - 2, 120, 16);
    controlArea = { W - 650, 14, 330, 48 };
    listenButton.setBounds (controlArea.getX(), 18, 108, 32);
    resetButton.setBounds (controlArea.getX() + 116, 18, 80, 32);
    profilesButton.setBounds (controlArea.getX() + 204, 18, 112, 32);
    statusArea = { 380, 26, controlArea.getX() - 400, 22 };
    stripeArea = {};

    // sidebar
    navAnalyze.setBounds (sidebarArea.getX() + 10, sidebarArea.getY() + 14, sidebarArea.getWidth() - 20, 40);
    navMix.setBounds (sidebarArea.getX() + 10, sidebarArea.getY() + 60, sidebarArea.getWidth() - 20, 40);

    // STEPS (both pages): where you are, and the one button that does the next step
    stepBar.setBounds (mx + 14, 100, mw - 262, 38);
    nextButton.setBounds (mr - 236, 96, 222, 46);
    // REFERENCE (both pages)
    genreBar.setBounds (mx + 120, 172, mw - 450, 42);
    soundsLike.setBounds (mr - 314, 166, 298, 54);
    tabsArea = {};

    // ANALYZE
    score.setBounds (mx + 16, 274, 214, 252);
    chart.setBounds (mx + 246, 280, mw - 262, 240);
    reportSel.setBounds (mr - 236, 242, 220, 26);
    vitals.setBounds (mx + 16, 536, mw - 32, 96);
    viewport.setBounds (mx + 16, 690, mw - 32, H - 12 - 690 - 14);
    verdict.setItems (report.items, viewport.getWidth() - 12);
    copyButton.setBounds (mr - 150, 656, 134, 26);

    // MIX
    stages.setBounds (mx + 16, 278, mw - 228, 132);
    outLabel.setBounds (mr - 200, 300, 184, 20);
    outSel->setBounds (mr - 200, 326, 184, 32);
    chainView.setBounds (mx + 16, 470, mw - 32, 172);
    newRxButton.setBounds (mr - 146, 432, 130, 26);
    logViewport.setBounds (mx + 16, 700, mw - 32, H - 12 - 700 - 14);
    changeLog.setEntries (proc.getLog(), logViewport.getWidth() - 12, {});
    stepList.setBounds (0, 0, 0, 0);
    builtInButton.setBounds (0, 0, 0, 0);

    overlord.setBounds (rightArea);
    diagButton.setBounds (page == 0 ? juce::Rectangle<int> (mr - 334, 656, 176, 26) : juce::Rectangle<int> (mr - 196, 664, 180, 26));
    layoutFixPage();
    outLabel.setBounds (mr - 200, 300, 184, 20);   // after the retired fix page's layout
    outSel->setBounds (mr - 200, 326, 184, 32);
    buildBackdrop();
}

void MasterEditor::layoutFixPage()
{
    // left column: THE CURE
    outLabel.setBounds (34, 309, 66, 24);
    outSel->setBounds (100, 307, 166, 28);
    autoFixButton.setBounds (28, 339, 238, 41);
    fixOnButton.setBounds (28, 382, 238, 30);
    matchButton.setBounds (28, 416, 238, 30);
    placeKnob (*amountKnob, { 28, 452, 238, 110 });
    fixInfo.setBounds (28, 568, 238, 154);

    auto header = [] (juce::Rectangle<int> plate, FixSection& s)
    {
        s.plate = plate;
        if (plate.getWidth() > 400)
        {
            s.on.setBounds (plate.getRight() - 72, plate.getY() + 4, 64, 22);
            s.autoBtn.setBounds (plate.getRight() - 132, plate.getY() + 5, 54, 20);
        }
        else
        {   // small plates: title on top, AUTO + ON underneath
            s.autoBtn.setBounds (plate.getX() + 12, plate.getY() + 26, 60, 22);
            s.on.setBounds (plate.getRight() - 76, plate.getY() + 25, 64, 24);
        }
    };
    // EQ
    const juce::Rectangle<int> eqPlate { 288, 282, 796, 236 };
    header (eqPlate, *sections[0]);
    const float cw = 772.0f / (float) mst::kNumBands;
    for (int b = 0; b < mst::kNumBands; ++b)
        eqSliders[(size_t) b]->setBounds (300 + (int) (cw * (float) b), 330, (int) cw, 150);
    sections[0]->why.setBounds (300, 494, 772, 20);

    // bottom row
    const int y = 528, h = 204, w = 191;
    const std::array<int, 4> xs { 288, 490, 692, 893 };
    header ({ xs[0], y, w, h }, *sections[1]);
    placeKnob (*levelerKnob, { xs[0] + 8, y + 54, 86, 96 });
    placeKnob (*tameKnob, { xs[0] + 97, y + 54, 86, 96 });
    sections[1]->why.setBounds (xs[0] + 10, y + 152, w - 20, 48);

    header ({ xs[1], y, w, h }, *sections[2]);
    placeKnob (*widthKnob, { xs[1] + 6, y + 54, 86, 96 });
    bassMonoButton.setBounds (xs[1] + 94, y + 88, 90, 30);
    sections[2]->why.setBounds (xs[1] + 10, y + 152, w - 20, 48);

    header ({ xs[2], y, w, h }, *sections[3]);
    humSel->setBounds (xs[2] + 12, y + 64, w - 24, 40);
    sections[3]->why.setBounds (xs[2] + 10, y + 114, w - 20, 86);

    header ({ xs[3], y, w, h }, *sections[4]);
    placeKnob (*gainKnob, { xs[3] + 6, y + 54, 86, 96 });
    ceilSel->setBounds (xs[3] + 96, y + 88, 88, 30);
    sections[4]->why.setBounds (xs[3] + 10, y + 152, w - 20, 48);
}

//==============================================================================
void MasterEditor::refreshGenres()
{
    proc.refreshSongProfiles();
    const auto& lib = proc.getLibrary();
    juce::StringArray ids { "auto" }, names { "AUTO|CLOSEST MATCH" };
    for (int i = 0; i < lib.numBuiltIn(); ++i)
    {
        const auto& g = lib.genres()[(size_t) i];
        ids.add (g.id);
        names.add (g.name.toUpperCase() + "|" + (g.tracks > 0 ? juce::String (g.tracks) + " REFERENCE SONGS" : juce::String ("FACTORY")));
    }
    auto choice = proc.getGenreChoice();
    if (choice != "auto" && lib.indexOf (choice) < 0) choice = "auto";
    // the last button: your own profiles (a folder of songs each)
    const int nMine = (int) lib.genres().size() - lib.numBuiltIn();
    if (lib.isCustom (choice))
    {
        const auto& g = lib.genres()[(size_t) lib.indexOf (choice)];
        ids.add (choice);
        names.add (g.name.toUpperCase() + "|MY PROFILE  //  " + juce::String (g.tracks) + (g.tracks == 1 ? " SONG" : " SONGS"));
    }
    else
    {
        ids.add ("__mine");
        names.add ("MY PROFILES|" + (nMine > 0 ? juce::String (nMine) + (nMine == 1 ? " PROFILE" : " PROFILES") : juce::String ("FROM YOUR SONGS")));
    }
    genreBar.setGenres (ids, names);
    genreBar.setSelected (choice);
    lastLib = proc.getLibrary().version.load();
}

void MasterEditor::updateReport()
{
    bool saved = false;
    const auto pre = proc.getDisplayFeatures (saved);
    const auto post = proc.getAfterFeatures();
    // the genre is always judged from your mix as it comes in
    const auto target = proc.resolveTarget (pre);
    const auto& genres = proc.getLibrary().genres();
    if (target.index < 0 || target.index >= (int) genres.size()) return;
    const auto& gp = genres[(size_t) target.index];
    const auto fx = reportAfter ? post : pre;
    if (reportAfter) saved = false;
    report = mst::advise (fx, gp, proc.headroomMode());
    // set-up first: The Servants have to hear the same play-through as The Master, so they go on before you play
    if (proc.getChainStage() == 0 && ! reportAfter)
    {
        int servants = 0;
        for (auto& pr : proc.getPeers()) if (pr.kind == "servant") ++servants;
        mst::Suggestion su;
        su.sev = mst::Sev::info; su.area = "SET-UP";
        if (servants == 0)
        {
            su.title = "PUT A TRACK PLUGIN ON EVERY TRACK";
            su.body = "Before you play the song: Mix Bus on the master bus (last), and on every track its Mix System plugin: Vocals, Guitar, Bass, Drums or Keys "
                      "(each sets its ROLE from the track name: check them). They listen along with Mix Bus, so one play-through is enough for the whole prescription.";
            su.plugin = "VOCALS / GUITAR / BASS / DRUMS / KEYS"; su.tip = "Insert the matching one on each track and check its ROLE (it reads the track name), then press RESET here and play the song from the top.";
        }
        else
        {
            su.title = juce::String (servants) + (servants == 1 ? " TRACK LISTENING" : " TRACKS LISTENING");
            su.body = "Every track with its track plugin is being heard along with the mix. Missing one? Add it now, then RESET and play again.";
        }
        report.items.insert (report.items.begin(), su);
    }

    // FIX IT page: scores, the plan's reasons, AUTO markers
    {
        fixInfo.before = pre.valid ? mst::advise (pre, gp, proc.headroomMode()).score : -1;
        fixInfo.after = post.valid && proc.isFixOn() ? mst::advise (post, gp, proc.headroomMode()).score : -1;
        const auto& plan = proc.getPlan();
        fixInfo.cantFix = plan.valid ? plan.cantFix : juce::StringArray();
        if (! plan.valid) fixInfo.setFrom = pre.valid ? "Press AUTO FIX to correct what Mix Bus heard." : "Play the whole song, then press AUTO FIX.";
        else fixInfo.setFrom = "Set from " + mmss (plan.seconds) + " of your mix, aiming at " + plan.genreName.toUpperCase() + "."
                             + (post.valid && proc.isFixOn() ? juce::String() : juce::String ("  Play it again to score the result."));
        fixInfo.repaint();
        const juce::String none = "Press AUTO FIX, or set this section yourself.";
        sections[0]->why.setText (plan.valid ? plan.whyEq : none, juce::dontSendNotification);
        sections[1]->why.setText (plan.valid ? plan.whyDyn : none, juce::dontSendNotification);
        sections[2]->why.setText (plan.valid ? plan.whyStereo : none, juce::dontSendNotification);
        sections[3]->why.setText (plan.valid ? plan.whyHum : none, juce::dontSendNotification);
        sections[4]->why.setText (plan.valid ? plan.whyLoud : none, juce::dontSendNotification);
        auto mark = [&] (juce::Slider& sl, double v) { if (plan.valid) sl.getProperties().set ("auto", v); else sl.getProperties().remove ("auto"); sl.repaint(); };
        for (int b = 0; b < mst::kNumBands; ++b) mark (*eqSliders[(size_t) b], plan.p.eq[(size_t) b]);
        mark (levelerKnob->slider, plan.p.leveler * 100.0);
        mark (tameKnob->slider, plan.p.glue * 100.0);
        mark (widthKnob->slider, plan.p.width * 100.0);
        mark (gainKnob->slider, plan.p.gainDb);

        if (proc.isPluginMode())
        {
            const auto& cp = proc.getChainPlan();
            const int stage = proc.getChainStage();
            fixInfo.before = cp.valid ? mst::advise (cp.before, gp, proc.headroomMode()).score : (pre.valid ? mst::advise (pre, gp, proc.headroomMode()).score : -1);
            fixInfo.after = stage >= 2 && post.valid ? mst::advise (post, gp, proc.headroomMode()).score : -1;
            fixInfo.cantFix = cp.valid ? cp.cantFix : juce::StringArray();
            fixInfo.setFrom = stage == 0 ? (pre.valid ? "Ready: press PRESCRIBE." : "Play the whole song first.")
                            : "Prescription from " + mmss (cp.seconds) + " of your mix, aiming at " + cp.genreName.toUpperCase() + "."
                              + (stage >= 2 && ! post.valid ? juce::String ("  Play it again to score the result.") : juce::String());
            fixInfo.repaint();
        }
    }

    // detector
    soundsLike.ready = pre.valid && ! target.guesses.empty();   // the genre is about your mix, not the fixed output
    soundsLike.locked = ! target.automatic;
    soundsLike.lockedName = gp.name;
    if (soundsLike.ready)
    {
        soundsLike.first = genres[(size_t) target.guesses[0].index].name;
        soundsLike.p1 = target.guesses[0].probability;
        soundsLike.second = target.guesses.size() > 1 ? genres[(size_t) target.guesses[1].index].name : juce::String();
        soundsLike.p2 = target.guesses.size() > 1 ? target.guesses[1].probability : 0.0f;
    {
        const auto det = genres[(size_t) target.guesses[0].index].id;
        genreBar.setDetected (proc.getLibrary().isCustom (det) && det != proc.getGenreChoice() ? juce::String ("__mine") : det);
    }
    }
    else genreBar.setDetected ({});
    soundsLike.repaint();

    // chart
    chart.ready = fx.valid;
    chart.genre = gp.name;
    for (int b = 0; b < mst::kNumBands; ++b)
    {
        const auto st = gp.stat (mst::fBand0 + b);
        chart.dev[(size_t) b] = fx.band[(size_t) b] - st.mean;
        chart.sd[(size_t) b] = st.sd;
    }
    chart.repaint();

    // vitals
    auto row = [&] (const juce::String& label, int f, float lo, float hi, float v, const juce::String& value)
    {
        const auto st = gp.stat (f);
        return Vitals::Row { label, value, lo, hi, v, st.mean, st.sd, true, fx.valid, false };
    };
    vitals.rows.clear();
    vitals.rows.push_back (row ("LOUDNESS", mst::fLufs, -20, -4, fx.lufs, juce::String (fx.lufs, 1) + " LUFS"));
    vitals.rows.push_back ({ "TRUE PEAK", juce::String (fx.truePeak, 1) + " dBTP", -10, 2, fx.truePeak, -1.0f, 1.0f, false, fx.valid, fx.truePeak > -1.0f });
    vitals.rows.push_back (row ("PUNCH (PLR)", mst::fPlr, 3, 17, fx.plr, juce::String (fx.plr, 1) + " dB"));
    vitals.rows.push_back (row ("LOUDNESS RANGE", mst::fLra, 0, 16, fx.lra, juce::String (fx.lra, 1) + " LU"));
    vitals.rows.push_back (row ("STEREO WIDTH", mst::fWidth, -24, 0, fx.width, "S " + juce::String (fx.width, 1) + " dB"));
    vitals.rows.push_back (row ("MONO LOW END", mst::fLowCorr, 0, 1, fx.lowCorrelation, juce::String (fx.lowCorrelation, 2)));
    vitals.repaint();

    // verdict
    score.ready = report.ready;
    score.score = report.score; score.fixes = report.fixes; score.checks = report.checks; score.goods = report.goods;
    score.genre = gp.name + (target.automatic ? " (AUTO)" : "");
    score.saved = saved;
    score.repaint();
    const auto pos = viewport.getViewPosition();
    verdict.setItems (report.items, viewport.getWidth() - 12);
    viewport.setViewPosition (pos);

    // status line
    const auto t = mmss (pre.seconds);
    if (saved) statusText = "SAVED REPORT (" + t + ")  //  PLAY TO START A NEW ONE";
    else if (proc.getWorker().getSampleRate() <= 0) statusText = "WAITING FOR THE HOST TO START AUDIO";
    else statusText = juce::String (proc.isListening() ? "LISTENING" : "PAUSED") + "  //  " + t + " ANALYSED";
    repaint (statusArea);
}

void MasterEditor::timerCallback()
{
    if (++overlordTick % 3 == 0)
    {
        const auto ov = proc.getOverlordStatus();
        const juce::String title = proc.getChainStage() == 0 ? mainButtonText().trimCharactersAtEnd (" >") : chainButtonText();
        const juce::String detail = stepList.details.size() > stepList.current ? stepList.details[stepList.current] : juce::String();
        overlord.refresh (title, detail);
        // Overlord ran a step: show the page it's working on
        if (ov.isObject() && ov.getProperty ("state", "").toString() == "running" && page == 0 && proc.getChainStage() >= 1 && lastOverlord != 1) { lastOverlord = 1; setPage (1); }
        if (! ov.isObject()) lastOverlord = -1;
    }
    if (const int rv = proc.remoteVersion.load(); rv != lastRemote)   // Overlord (Claude) ran a step: show where things stand
    {
        const bool first = lastRemote == -1;
        lastRemote = rv;
        if (! first)
        {
            const int st = proc.getChainStage();
            if (st >= 2) { reportAfter = true; reportSel.setIndex (1); }
            if (st == 0 && ! proc.isWaitingForServants()) { reportAfter = false; reportSel.setIndex (0); }
            lastSnap = -1; lastChainSig = -1; lastLinkVersion = -1;
            setPage (st >= 1 ? 1 : 0);
            updateVisibility();
        }
    }
    {   // the step bar and the next-step button follow what's happening (a few times a second is plenty)
        static thread_local juce::uint32 lastSteps = 0;
        const auto nowMs = juce::Time::getMillisecondCounter();
        if (nowMs - lastSteps > 250 || lastSnap == -1) { lastSteps = nowMs; updateSteps(); }
    }
    if (proc.getLibrary().version.load() != lastLib) { refreshGenres(); lastSnap = -1; }
    const int snap = proc.getWorker().getSnapshotVersion() * 7919 + proc.getPostWorker().getSnapshotVersion();
    const auto choice = proc.getGenreChoice();
    if (snap != lastSnap || choice != lastGenre)
    {
        lastSnap = snap; lastGenre = choice;
        genreBar.setSelected (proc.getLibrary().indexOf (choice) >= 0 ? choice : juce::String ("auto"));
        updateReport();
    }

    // MY PLUGINS: chain status, the change log, what to do next
    if (page == 1 && proc.isPluginMode())
    {
        const int sig = proc.linkVersion.load() * 31 + proc.getChainStage() * 7 + (int) (juce::Time::getMillisecondCounter() / 700);
        if (sig != lastChainSig)
        {
            lastChainSig = sig;
            const auto& cp = proc.getChainPlan();
            chainView.hasPlan = cp.valid && proc.getChainStage() >= 1;
            chainView.steps = proc.chainStatus();
            chainView.tracks = proc.trackStatus();
            chainView.onTracks.clear();
            for (auto& l : cp.onTracks)   // per-track plugins now live in YOUR TRACKS; keep only general notes here
                if (! (l.startsWith ("DEAD AIR") || l.startsWith ("FLATLINER") || l.startsWith ("LOW BLOW") || l.startsWith ("THE TRACK PLUGIN") || l.startsWith ("THE TRACK PLUGINS")))
                    chainView.onTracks.add (l);
            chainView.stage = proc.getChainStage();
            chainView.rebuildTracks (proc.getChainStage() >= 1 ? cp.adds : std::vector<mst::ChainPlan::TrackAdd>());
            chainView.orderKnown = proc.chainOrderKnown();
            chainView.stage = proc.getChainStage();
            chainView.repaint();
            if (proc.linkVersion.load() != lastLinkVersion)
            {
                lastLinkVersion = proc.linkVersion.load();
                changeLog.setEntries (proc.getLog(), logViewport.getWidth() - 12,
                                      "Nothing changed yet. Every setting Mix Bus sends to your plugins is listed here, with the reason.");
            }
            const int stage = proc.getChainStage();
            bool allLinked = ! chainView.steps.empty(), inOrder = true;
            int linked = 0;
            for (auto& st : chainView.steps) { if (st.linked) ++linked; else allLinked = false; if (! st.orderOk) inOrder = false; }
            bool fromSaved = false;
            const auto heard = proc.getDisplayFeatures (fromSaved);
            const auto t = mmss (heard.seconds);
            juce::StringArray d;
            d.add ("Its track plugin on every track (Vocals, Guitar, Bass, Drums or Keys; check each ROLE), Mix Bus last on the master bus. Then RESET and play your song from the top ("
                   + t + " heard so far). The whole song is best.");
            d.add (t + " heard. Press PRESCRIBE (top right) and Mix Bus picks your plugins and every setting.");
            d.add ("Put the plugins where the lists show: the master bus in that order, and the tracks under YOUR TRACKS. "
                   + juce::String (linked) + " of " + juce::String ((int) chainView.steps.size()) + " bus plugins linked"
                   + (allLinked ? (chainView.orderKnown ? (inOrder ? ", in order." : ". ORDER WRONG: move them to match.") : ". Play a few seconds to check the order.") : juce::String (".")));
            d.add ("Everything is in place. Press APPLY (top right): Mix Bus sets every knob and logs the reason below.");
            d.add ("Done: every change is in the log. Play the song through again, then press REFINE (top right) to fine-tune from what came out. "
                   "Then fine-tune anything by ear on your plugins: POLISH keeps it. Big changes to the mix? START OVER.");
            const auto tuned = proc.fineTuning();
            {
                juce::StringArray names;
                for (auto& m : tuned) names.addIfNotAlreadyThere (m.plugin + " " + m.param.toUpperCase());
                d.add (juce::String ((int) tuned.size()) + " control" + (tuned.size() == 1 ? "" : "s") + " fine-tuned by ear ("
                       + names.joinIntoString (", ").substring (0, 140) + "). Play the song through, then press POLISH (top right): "
                       "Mix Bus keeps every one as you set it and brings the rest of the mix back to the reference around them.");
            }
            stepList.details = d;
            stepList.current = stage == 0 ? (heard.seconds >= 20.0 ? 1 : 0) : stage == 1 ? (allLinked ? 3 : 2) : (tuned.empty() ? 4 : 5);
            const bool outdated = proc.chainOutdated();
            if (outdated) { d.set (stepList.current, "Plugins added or removed on your tracks, or one has now heard the song: press UPDATE (top right). "
                                                    "Mix Bus plans them in from the same analysis."); stepList.details = d; }
            if (outdated != lastOutdated || nextButton.getButtonText() != chainButtonText()) updateVisibility();
            stepList.repaint();
            updateVisibility();
        }
    }

    // FIX IT: which sections you've overridden, live gain-reduction meters
    if (page == 1)
    {
        const bool planOk = proc.getPlan().valid;
        for (auto& sct : sections)
        {
            const bool ov = planOk && proc.isOverridden (sct->id);
            if ((bool) sct->autoBtn.getProperties()["overridden"] != ov) { sct->autoBtn.getProperties().set ("overridden", ov); sct->autoBtn.repaint(); }
            sct->autoBtn.setEnabled (planOk);
        }
        auto& ch = proc.getChain();
        fixInfo.limGr = std::max (ch.getLimiterGr(), fixInfo.limGr * 0.85f);
        fixInfo.tameGr = std::max (ch.getTamerGr(), fixInfo.tameGr * 0.85f);
        fixInfo.levDb = ch.getLevelerDb();
        fixInfo.fixOn = proc.isFixOn();
        fixInfo.repaint();
    }

    // lamp glows with the music while listening
    const float pk = proc.inPeak.exchange (0.0f);
    const float target = proc.isListening() ? juce::jlimit (0.0f, 1.0f, 0.25f + pk * 0.9f) : 0.0f;
    activity += (target - activity) * 0.3f;
    lamp.heat = activity;
    lamp.repaint();

    auto& rng = juce::Random::getSystemRandom();
    const float before = flicker;
    flicker = rng.nextFloat() < 0.012f ? rng.nextFloat() : flicker * 0.5f;
    if (std::abs (flicker - before) > 0.01f) repaint (logoArea.expanded (6, 8));
}

//==============================================================================
void MasterEditor::showMessage (const juce::String& title, const juce::String& text)
{
    juce::Component::SafePointer<MasterEditor> safe (this);
    dialog = std::make_unique<MasterDialog> (title, text, juce::StringArray { "OK" }, [safe] (int)
    {
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->dialog.reset(); });
    });
    addAndMakeVisible (*dialog);
    dialog->setBounds (getLocalBounds());
}

void MasterEditor::copyReport()
{
    juce::SystemClipboard::copyTextToClipboard (reportText());
    showMessage ("REPORT COPIED", "The full report is on your clipboard. Paste it into your notes, an email or a message.");
}

juce::String MasterEditor::reportText() const
{
    bool saved = false;
    const auto fx = proc.getDisplayFeatures (saved);
    juce::String s;
    s << "MIX BUS - mix report (Castle Danger Music Company)\n";
    s << "Compared with: " << report.genreName << "    Score: " << (report.ready ? juce::String (report.score) : juce::String ("--")) << "/100\n";
    if (fx.valid)
        s << "Loudness " << juce::String (fx.lufs, 1) << " LUFS, true peak " << juce::String (fx.truePeak, 1) << " dBTP, PLR " << juce::String (fx.plr, 1)
          << " dB, LRA " << juce::String (fx.lra, 1) << " LU, width " << juce::String (fx.width, 1) << " dB, low-end correlation " << juce::String (fx.lowCorrelation, 2)
          << ", " << mmss (fx.seconds) << " analysed\n";
    s << "\n";
    for (auto& it : report.items)
    {
        const char* tag = it.sev == mst::Sev::fix ? "[FIX]" : it.sev == mst::Sev::check ? "[CHECK]" : it.sev == mst::Sev::good ? "[GOOD]" : "[NOTE]";
        s << tag << " " << it.title << "\n" << it.body << "\n";
        if (it.plugin.isNotEmpty()) s << "  -> " << it.plugin << ": " << it.tip << "\n";
        s << "\n";
    }
    return s;
}

juce::String MasterEditor::diagnosticsText() const
{
    auto line = [] (const juce::String& t) { return "\n==============================================================================\n" + t + "\n==============================================================================\n"; };
    auto json = [] (const juce::var& v) { return juce::JSON::toString (v, true); };
    auto fmtMap = [] (const std::map<juce::String, float>& m) { juce::StringArray a; for (auto& [k, v] : m) a.add (k + "=" + juce::String (v, 2)); return a.joinIntoString (", "); };
    const auto& cp = proc.getChainPlan();
    const int stage = proc.getChainStage();
    juce::String s;
    s << "MIX BUS - DIAGNOSTICS (Castle Danger Music Company)\n";
    s << "Version " << JucePlugin_VersionString << "   " << juce::Time::getCurrentTime().toString (true, true) << "\n";
    s << "Host: " << juce::PluginHostType().getHostDescription() << "   " << juce::SystemStats::getOperatingSystemName()
      << "   " << juce::String (juce::roundToInt (proc.getSampleRate())) << " Hz\n";
    s << "OUTPUT: " << (proc.headroomMode() ? "-6 dB (pre-master)" : "-1 dB (finished master)") << "   Genre choice: " << proc.getGenreChoice()
      << "   Stage: " << (stage == 0 ? "not prescribed" : stage == 1 ? "prescribed" : "applied")
      << (proc.chainOutdated() ? " (UPDATE pending)" : "") << "\n";

    s << line ("REPORT (" + juce::String (reportAfter ? "AFTER FIXES" : "YOUR MIX") + ")") << reportText();
    {
        bool saved = false;
        const auto fx = proc.getDisplayFeatures (saved);
        s << "Measurements" << (saved ? " (from the saved project)" : "") << ": " << json (fx.toVar()) << "\n";
    }

    s << line ("PRESCRIPTION");
    if (! cp.valid) s << "(none yet)\n";
    else
    {
        s << "Aimed at " << cp.genreName << " from " << mmss (cp.seconds) << " of the mix" << (cp.headroom ? ", OUTPUT -6 dB" : ", OUTPUT -1 dB") << "\n";
        s << "Your mix as it was measured for the prescription (before any fixes): LUFS " << juce::String (cp.before.lufs, 1) << ", true peak "
          << juce::String (cp.before.truePeak, 1) << " dBTP, PLR " << juce::String (cp.before.plr, 1) << " dB, LRA " << juce::String (cp.before.lra, 1)
          << " LU, width " << juce::String (cp.before.width, 1) << " dB\n  " << json (cp.before.toVar()) << "\n\nMASTER BUS\n";
        int i = 1;
        for (auto& st : cp.steps) s << "  " << i++ << " " << st.name << ": " << st.role << "\n     " << fmtMap (st.params) << "\n";
        s << "  " << i << " Mix Bus (last): tone EQ " << (cp.masterEq ? "on" : "off") << " + safety limiter\n\nPLANNED CHANGES\n";
        for (auto& c : cp.changes) s << "  [" << mst::plugDisplayName (c.plugin) << "] " << c.label << " -> " << juce::String (c.to, 2) << " " << c.unit << "   " << c.why << "\n";
        s << "\nTRACK PLANS\n";
        for (auto& t : cp.tracks)
        {
            s << "  " << mst::plugDisplayName (t.kind) << " on " << t.name << " (" << t.role << (t.share >= 0 ? ", " + juce::String (t.share * 100.0f, 1) + "% of the mix" : juce::String()) << "): " << t.summary() << "\n";
            s << "     " << fmtMap (t.params) << "\n";
            for (auto& w : t.why) s << "     - " << w << "\n";
        }
        if (! cp.adds.empty()) { s << "\nASKED TO ADD\n"; for (auto& a : cp.adds) s << "  " << mst::plugDisplayName (a.kind) << " on " << (a.track.isNotEmpty() ? a.track : juce::String ("guitar + bass tracks")) << ": " << a.why << "\n"; }
        if (! cp.onTracks.isEmpty()) s << "\nNOTES\n  " << cp.onTracks.joinIntoString ("\n  ") << "\n";
        if (cp.tracksNote.isNotEmpty() && ! cp.onTracks.contains (cp.tracksNote)) s << "  " << cp.tracksNote << "\n";
        if (! cp.cantFix.isEmpty()) s << "\nCAN'T FIX\n  " << cp.cantFix.joinIntoString ("\n  ") << "\n";
    }

    s << line ("MASTER BUS STATUS");
    for (auto& st : proc.chainStatus())
        s << "  " << st.name << ": " << (st.linked ? "linked" : "NOT FOUND") << ", position " << st.position << (st.orderOk ? ", order ok" : ", ORDER WRONG") << "\n";
    s << "  order known: " << (proc.chainOrderKnown() ? "yes" : "no (play a few seconds)") << "\n";

    s << line ("YOUR TRACKS");
    for (auto& t : proc.trackStatus())
        s << "  " << (t.name.isNotEmpty() ? t.name : juce::String ("(no name)")) << "  [" << mst::plugDisplayName (t.kind) << ", " << t.role << "]  "
          << (t.linked ? "linked" : "NOT LINKED") << (t.planned ? ", planned" : ", not in the plan") << "  " << t.summary << "\n";

    s << line ("WHAT I CHANGED & WHY");
    if (proc.getLog().empty()) s << "(nothing applied yet)\n";
    for (auto& e : proc.getLog())
        s << "  [" << e.plugin << "] " << e.title << (e.confirmed ? "  (confirmed)" : "  (not confirmed)") << "\n     " << e.detail.replace ("\n", "\n     ") << "\n";

    s << line ("EVERY LINKED PLUGIN: SETTINGS AND MEASUREMENTS");
    for (auto& p : proc.getPeers())
        s << "  " << mst::plugDisplayName (p.kind) << " " << p.version << "  id " << p.id << "\n     settings: " << json (p.params)
          << "\n     measured: " << json (p.extra) << "\n";
    return s;
}

void MasterEditor::exportDiagnostics()
{
    const auto name = "Mix Bus diagnostics " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H%M") + ".txt";
    chooser = std::make_unique<juce::FileChooser> ("Export diagnostics", juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile (name), "*.txt");
    juce::Component::SafePointer<MasterEditor> safe (this);
    const auto text = diagnosticsText();
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [safe, text] (const juce::FileChooser& fc)
    {
        if (safe == nullptr || fc.getResult() == juce::File()) return;
        const bool ok = fc.getResult().replaceWithText (text);
        safe->showMessage (ok ? "DIAGNOSTICS SAVED" : "COULDN'T SAVE",
                           ok ? "Saved " + fc.getResult().getFileName() + ": the report, the prescription, the change log and every track's measurements. "
                                "Send it to Castle Danger Music Company with a note on what sounded wrong."
                              : "Couldn't write the file there. Try your Desktop or Documents folder.");
    });
}

void MasterEditor::showMyProfilesMenu()
{
    proc.getSongFolders().scanNow();
    proc.refreshSongProfiles();
    refreshGenres();
    const auto& lib = proc.getLibrary();
    const auto folders = proc.getSongFolders().getFolders();
    juce::PopupMenu m;
    m.addSectionHeader ("MY PROFILES  //  FROM YOUR SONGS");
    int i = 0;
    for (auto& f : folders)
    {
        const bool ready = f.songs > 0 && lib.indexOf (f.id) >= 0;
        juce::String label = f.name + "  (" + (f.songs > 0 ? juce::String (f.songs) + (f.songs == 1 ? " song" : " songs") : juce::String ("empty: add songs")) + ")";
        if (f.failed > 0) label << "  " << f.failed << " couldn't be read";
        m.addItem (200 + i, label, ready, proc.getGenreChoice() == f.id);
        ++i;
    }
    for (int k = lib.numBuiltIn(); k < (int) lib.genres().size(); ++k)   // from a project, folder not on this computer
    {
        const auto& g = lib.genres()[(size_t) k];
        bool listed = false; for (auto& f : folders) if (f.id == g.id) listed = true;
        if (! listed) m.addItem (400 + k, g.name + "  (saved with this project)", true, proc.getGenreChoice() == g.id);
    }
    if (folders.empty()) m.addItem (99, "No profiles yet. Make one below: any songs you like.", false);
    const auto meas = proc.getSongFolders().getMeasuring();
    if (meas.isNotEmpty()) m.addItem (98, "Measuring " + meas + "...", false);
    m.addSeparator();
    m.addItem (1, "New profile from songs...");
    m.addItem (2, "Open the My Profiles folder");
    if (lib.isCustom (proc.getGenreChoice())) m.addItem (3, "Back to AUTO");

    juce::Component::SafePointer<MasterEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&genreBar).withParentComponent (this),
        [safe, folders] (int r)
        {
            if (safe == nullptr || r == 0) return;
            auto& self = *safe;
            if (r == 1) self.promptNewSongProfile();
            else if (r == 2) { mst::SongFolders::ensureRoot(); mst::SongFolders::root().startAsProcess(); }
            else if (r == 3) self.proc.setGenreChoice ("auto");
            else if (r >= 200 && r < 400 && r - 200 < (int) folders.size()) self.proc.setGenreChoice (folders[(size_t) (r - 200)].id);
            else if (r >= 400) self.proc.setGenreChoice (self.proc.getLibrary().genres()[(size_t) (r - 400)].id);
            self.refreshGenres();
            self.lastSnap = -1;
        });
}

void MasterEditor::promptNewSongProfile()
{
    nameDialog = std::make_unique<juce::AlertWindow> ("NEW PROFILE FROM SONGS",
        "Name it anything (\"My Band\", \"90s Grunge\", \"Album Sound\"). Mix Bus makes a folder with that name and opens it: "
        "drop in finished songs that sound the way you want your mix to sound. One is enough; three or more is better.",
        juce::MessageBoxIconType::NoIcon, this);
    nameDialog->addTextEditor ("name", "", "Profile name");
    nameDialog->addButton ("CREATE", 1, juce::KeyPress (juce::KeyPress::returnKey));
    nameDialog->addButton ("CANCEL", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    nameDialog->setColour (juce::AlertWindow::backgroundColourId, neo::panel);
    nameDialog->setColour (juce::AlertWindow::textColourId, pal::paint);
    nameDialog->setColour (juce::AlertWindow::outlineColourId, pal::rust);
    juce::Component::SafePointer<MasterEditor> safe (this);
    nameDialog->enterModalState (true, juce::ModalCallbackFunction::create ([safe] (int result)
    {
        if (safe == nullptr) return;
        auto& self = *safe;
        if (result == 1 && self.nameDialog != nullptr)
        {
            juce::File dir;
            if (self.proc.createSongProfile (self.nameDialog->getTextEditorContents ("name"), dir))
            {
                dir.startAsProcess();
                self.showMessage ("ADD YOUR SONGS", "Drop songs into the \"" + dir.getFileName() + "\" folder that just opened (WAV, AIFF, FLAC, MP3, OGG"
                                  #if JUCE_MAC
                                  ", M4A"
                                  #endif
                                  "). Mix Bus measures them in the background; then pick it under REFERENCE GENRE > MY PROFILES.");
            }
            else self.showMessage ("COULDN'T MAKE IT", "That name can't be used as a folder name. Try another.");
        }
        self.nameDialog.reset();
    }), false);
}

void MasterEditor::showProfilesMenu()
{
    auto& lib = proc.getLibrary();
    const bool admin = juce::ModifierKeys::getCurrentModifiersRealtime().isShiftDown();
    bool saved = false;
    const auto fx = proc.getDisplayFeatures (saved);

    juce::PopupMenu m;
    m.addSectionHeader (lib.describe());
    if (lib.getUserError().isNotEmpty()) m.addItem (99, "Your profile pack has a problem: " + lib.getUserError(), false);
    m.addItem (1, "Import profile pack...");
    m.addItem (2, "Open profiles folder");
    m.addItem (3, "Restore factory profiles", lib.usingUserPack());
    m.addSeparator();
    m.addItem (6, "New profile from my songs...");
    m.addItem (7, "Open the My Profiles folder");
    juce::PopupMenu refs;
    if (admin)
    {
        m.addSeparator();
        m.addSectionHeader ("ADMIN");
        for (int i = 0; i < (int) lib.genres().size(); ++i)
        {
            const auto& g = lib.genres()[(size_t) i];
            refs.addItem (100 + i, g.name + "  (" + (g.tracks > 0 ? juce::String (g.tracks) + " songs" : juce::String ("factory seed")) + ")", fx.valid);
        }
        m.addSubMenu ("Add this analysis as a reference song for", refs, fx.valid);
        m.addItem (4, "Export profile pack...");
        m.addItem (5, "Copy analysis numbers (JSON)", fx.valid);
    }

    juce::Component::SafePointer<MasterEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&profilesButton).withParentComponent (this),
        [safe, fx] (int r)
        {
            if (safe == nullptr || r == 0) return;
            auto& self = *safe;
            auto& lib = self.proc.getLibrary();
            if (r == 1)
            {
                self.chooser = std::make_unique<juce::FileChooser> ("Import a Mix Bus profile pack", juce::File::getSpecialLocation (juce::File::userHomeDirectory), "*.json");
                self.chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe] (const juce::FileChooser& fc)
                {
                    if (safe == nullptr || fc.getResult() == juce::File()) return;
                    const auto err = safe->proc.getLibrary().importPack (fc.getResult());
                    if (err.isNotEmpty()) safe->showMessage ("IMPORT FAILED", "That file couldn't be used: " + err + ".");
                    else safe->showMessage ("PROFILES UPDATED", "Now using " + safe->proc.getLibrary().describe() + ". Every copy of Mix Bus on this computer uses it.");
                });
            }
            else if (r == 2)
            {
                auto dir = mst::ProfileLibrary::getProfilesFolder();
                dir.createDirectory();
                dir.startAsProcess();
            }
            else if (r == 3)
            {
                const auto err = lib.restoreFactory();
                self.showMessage (err.isEmpty() ? "FACTORY PROFILES" : "COULDN'T RESTORE", err.isEmpty() ? "Back to the profiles that came with the plugin (" + lib.getFactory().packVersion + ")." : err);
            }
            else if (r == 4)
            {
                const auto ver = juce::Time::getCurrentTime().formatted ("%Y.%m.%d");
                self.chooser = std::make_unique<juce::FileChooser> ("Export profile pack", juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile ("the-master-profiles-" + ver + ".json"), "*.json");
                self.chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [safe, ver] (const juce::FileChooser& fc)
                {
                    if (safe == nullptr || fc.getResult() == juce::File()) return;
                    const auto err = safe->proc.getLibrary().exportPack (fc.getResult(), ver);
                    safe->showMessage (err.isEmpty() ? "PACK EXPORTED" : "EXPORT FAILED", err.isEmpty() ? "Saved " + fc.getResult().getFileName() + ". Upload it for your users, or put it in the repo as Profiles/factory.json for the next release." : err);
                });
            }
            else if (r == 6) self.promptNewSongProfile();
            else if (r == 7) { mst::SongFolders::ensureRoot(); mst::SongFolders::root().startAsProcess(); }
            else if (r == 5)
            {
                juce::SystemClipboard::copyTextToClipboard (juce::JSON::toString (fx.toVar(), false));
                self.showMessage ("COPIED", "The measured numbers are on the clipboard as JSON.");
            }
            else if (r >= 100 && r - 100 < (int) lib.genres().size())
            {
                const auto g = lib.genres()[(size_t) (r - 100)];
                const auto err = lib.addReference (g.id, fx);
                if (err.isNotEmpty()) { self.showMessage ("NOT ADDED", err); return; }
                const auto* ng = lib.getUser().find (g.id);
                self.showMessage ("REFERENCE ADDED", mmss (fx.seconds) + " of audio added to " + g.name.toUpperCase() + ". The profile is now built from "
                                  + juce::String (ng != nullptr ? ng->tracks : 1) + " reference song(s). Press RESET, play the next reference, and add it too.");
            }
        });
}

//==============================================================================
void MasterEditor::buildBackdrop()
{
    const float scale = 2.0f;
    const int W = getWidth(), H = getHeight();
    if (W <= 0 || H <= 0) return;
    const int bi = backdropIndex();
    if (backdropCache[(size_t) bi].isValid() && backdropCache[(size_t) bi].getWidth() == (int) (W * scale)) { backdrop = backdropCache[(size_t) bi]; return; }

    const int mx = mainArea.getX(), mw = mainArea.getWidth();
    plates.clear();
    plates.push_back ({ "", { mx, 88, mw, 66 } });
    plates.push_back ({ "REFERENCE", { mx, 160, mw, 68 } });
    if (page == 0)
    {
        plates.push_back ({ "MIX ANALYSIS", { mx, 236, mw, 406 } });
        plates.push_back ({ "THE REPORT", { mx, 650, mw, H - 12 - 650 } });
    }
    else
    {
        plates.push_back ({ "MIX BUS STAGES  //  DYNAMIC EQ  >  CLIPPER  >  GLUE", { mx, 236, mw, 186 } });
        plates.push_back ({ "THE PRESCRIPTION  //  MASTER BUS AND EVERY TRACK", { mx, 430, mw, 222 } });
        plates.push_back ({ "WHAT I CHANGED & WHY", { mx, 660, mw, H - 12 - 660 } });
    }

    backdrop = juce::Image (juce::Image::RGB, (int) ((float) W * scale), (int) ((float) H * scale), false);
    juce::Graphics g (backdrop);
    g.addTransform (juce::AffineTransform::scale (scale));
    neo::fillBackground (g, getLocalBounds().toFloat());

    // header bar
    g.setColour (neo::bg.withAlpha (0.55f)); g.fillRect (headerArea.toFloat());
    g.setColour (neo::edge); g.drawLine (0, (float) headerArea.getBottom() - 0.5f, (float) W, (float) headerArea.getBottom() - 0.5f, 1.0f);
    neo::drawLogo (g, logoArea.toFloat(), "MIX", "BUS", "INTELLIGENT MIX SYSTEM");
    neo::drawMark (g, crestArea.toFloat());
    g.setColour (neo::text); g.setFont (neo::caps (11.5f));
    g.drawText ("CASTLE DANGER", badgeArea.withTrimmedRight (8).withHeight (24).translated (0, 4), juce::Justification::centredRight);
    g.setColour (neo::textDim); g.setFont (neo::caps (9.5f, false));
    g.drawText ("MUSIC COMPANY  //  V" + juce::String (JucePlugin_VersionString), badgeArea.withTrimmedRight (8).withTrimmedTop (26).withHeight (16), juce::Justification::centredRight);
    neo::drawWell (g, statusArea.toFloat(), 6.0f);

    // sidebar
    neo::drawPanel (g, sidebarArea.toFloat());
    {
        auto foot = sidebarArea.toFloat().removeFromBottom (120.0f).reduced (14.0f, 10.0f);
        neo::drawMark (g, foot.removeFromTop (46.0f).withSizeKeepingCentre (46.0f, 46.0f));
        g.setColour (neo::textDim); g.setFont (neo::caps (9.5f, false));
        g.drawFittedText ("CASTLE DANGER\nMUSIC COMPANY\nWE MAKE MUSIC", foot.toNearestInt(), juce::Justification::centredTop, 3, 0.8f);
    }

    // panels
    for (auto& pl : plates)
    {
        neo::drawPanel (g, pl.bounds.toFloat());
        neo::drawTitle (g, pl.bounds.toFloat(), pl.title);
    }
    // insets
    std::vector<juce::Component*> wells { &soundsLike };
    if (page == 0) for (auto* c : { (juce::Component*) &chart, (juce::Component*) &viewport }) wells.push_back (c);
    else for (auto* c : { (juce::Component*) &chainView, (juce::Component*) &logViewport }) wells.push_back (c);
    for (auto* c : wells) neo::drawWell (g, c->getBounds().toFloat().expanded (4.0f));
    if (page == 1)
    {
        g.setColour (neo::edge);
        const float x = (float) stages.getRight() + 12.0f;
        g.drawLine (x, 290.0f, x, 410.0f, 1.0f);
    }
    backdropCache[(size_t) bi] = backdrop;
}

void MasterEditor::paint (juce::Graphics& g)
{
    if (backdrop.isValid()) g.drawImage (backdrop, getLocalBounds().toFloat());
    else g.fillAll (neo::bg);
    const bool listening = proc.isListening();
    neo::drawLamp (g, { (float) statusArea.getX() + 14.0f, (float) statusArea.getCentreY() }, 3.5f, neo::teal, listening);
    g.setColour (listening ? neo::text : neo::textDim);
    g.setFont (neo::caps (11.0f, false));
    g.drawFittedText (statusText, statusArea.withTrimmedLeft (28).reduced (4, 0), juce::Justification::centredLeft, 1, 0.6f);
}

//==============================================================================
OverlordPanel::OverlordPanel (MasterProcessor& p) : proc (p)
{
    stopButton.getProperties().set ("danger", true);
    approveButton.getProperties().set ("primary", true);
    stopButton.setTooltip ("Ask Overlord to stop after the step it's on.");
    approveButton.setTooltip ("Your OK for the plan: Overlord applies it (the same as saying go to Claude).");
    addChildComponent (stopButton);
    addChildComponent (approveButton);
}

void OverlordPanel::resized()
{
    auto r = getLocalBounds().reduced (16, 16);
    approveButton.setBounds (r.removeFromBottom (52));
    r.removeFromBottom (10);
    stopButton.setBounds (r.removeFromBottom (40));
}

void OverlordPanel::refresh (const juce::String& title, const juce::String& detail)
{
    const auto st = proc.getOverlordStatus();
    const auto state = st.getProperty ("state", "").toString();
    const bool changed = juce::JSON::toString (st) != juce::JSON::toString (status) || title != nextTitle || detail != nextDetail;
    status = st; nextTitle = title; nextDetail = detail;
    stopButton.setVisible (state == "running");
    approveButton.setVisible (state == "waiting_for_approval");
    if (state == "running") { spin += 0.08f; repaint(); }
    else if (changed) repaint();
}

void OverlordPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    neo::drawPanel (g, r);
    const bool here = status.isObject();
    const auto state = status.getProperty ("state", "").toString();
    auto head = r.removeFromTop (44.0f).reduced (16.0f, 0);
    g.setColour (neo::text); g.setFont (neo::caps (12.5f));
    g.drawText ("OVERLORD", head.toNearestInt(), juce::Justification::centredLeft);
    const juce::String tag = ! here ? "NOT CONNECTED" : state == "running" ? "ACTIVE" : state == "waiting_for_approval" ? "YOUR OK" : state == "failed" ? "STOPPED" : "READY";
    const auto tagCol = ! here ? neo::textFaint : state == "failed" ? neo::bad : state == "waiting_for_approval" ? neo::amber : neo::teal;
    g.setFont (neo::caps (10.5f));
    const float tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), tag) + 4.0f;
    neo::drawLamp (g, { head.getRight() - tw - 10.0f, head.getCentreY() }, 3.5f, tagCol, here);
    g.setColour (tagCol);
    g.drawText (tag, head.withTrimmedLeft (head.getWidth() - tw).toNearestInt(), juce::Justification::centredRight);
    g.setColour (neo::edge); g.drawLine (r.getX() + 16, r.getY(), r.getRight() - 16, r.getY(), 1.0f);

    auto body = r.reduced (16.0f, 14.0f);
    body.removeFromBottom (state == "running" ? 60.0f : state == "waiting_for_approval" ? 72.0f : 0.0f);
    auto bubble = [&] (juce::Rectangle<float> b, const juce::String& who, const juce::String& textIn, juce::Colour accent)
    {
        neo::drawWell (g, b, 10.0f);
        auto in = b.reduced (12.0f, 10.0f);
        g.setColour (accent); g.setFont (neo::caps (10.5f));
        g.drawText (who, in.removeFromTop (16.0f).toNearestInt(), juce::Justification::centredLeft);
        in.removeFromTop (4.0f);
        juce::AttributedString as; as.append (textIn, neo::font (13.0f), neo::text); as.setWordWrap (juce::AttributedString::byWord);
        juce::TextLayout tl; tl.createLayout (as, in.getWidth()); tl.draw (g, in.withHeight (juce::jmin (in.getHeight(), tl.getHeight())));
    };

    if (! here)
    {
        // no Overlord: the next step, in words
        bubble (body.removeFromTop (juce::jmin (body.getHeight() * 0.55f, 250.0f)), "NEXT STEP: " + nextTitle, nextDetail, neo::cyan);
        body.removeFromTop (12.0f);
        bubble (body.removeFromTop (juce::jmin (body.getHeight(), 150.0f)), "HANDS-OFF",
                "Ask Claude to mix it: Overlord runs every step here, bounces the song in Studio Pro and checks it against your references. "
                "It shows up in this column while it works.", neo::purple);
        return;
    }
    const auto title = status.getProperty ("title", "").toString();
    g.setColour (neo::text); g.setFont (neo::caps (13.0f));
    g.drawFittedText (title.isNotEmpty() ? title : juce::String ("WAITING FOR CLAUDE"), body.removeFromTop (22.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
    body.removeFromTop (8.0f);

    if (state == "waiting_for_approval")
    {
        const auto plan = status.getProperty ("plan", {});
        juce::String t = "The plan is ready";
        if (plan.getProperty ("aimed_at", "").toString().isNotEmpty()) t << ", aimed at " << plan.getProperty ("aimed_at", "").toString();
        if (plan.hasProperty ("score_before")) t << ". Your mix scores " << plan.getProperty ("score_before", "").toString() << " now";
        t << ". Mix Bus sets every track (" << plan.getProperty ("tracks", 0).toString() << ") and the master bus.";
        if (auto* f = plan.getProperty ("fixes", {}).getArray(); f != nullptr && ! f->isEmpty())
        {
            t << "\n\nIt fixes:";
            for (auto& x : *f) t << "\n  - " << x.toString();
        }
        t << "\n\nApprove it here or tell Claude to go.";
        bubble (body.removeFromTop (juce::jmin (body.getHeight(), 300.0f)), "WAITING FOR YOUR OK", t, neo::amber);
        return;
    }
    if (state == "done")
    {
        const auto d = status.getProperty ("done", {});
        juce::String t = "Done.";
        if (d.hasProperty ("score_after")) t << " The mix scores " << d.getProperty ("score_after", "").toString() << ".";
        if ((int) d.getProperty ("changes", 0) > 0) t << " " << d.getProperty ("changes", 0).toString() << " changes, each in the log with its reason.";
        t << " Fine-tune anything by ear, then ask for POLISH: Mix Bus keeps your moves.";
        bubble (body.removeFromTop (juce::jmin (body.getHeight(), 160.0f)), "FINISHED", t, neo::good);
        body.removeFromTop (12.0f);
    }
    if (state == "failed")
    {
        bubble (body.removeFromTop (juce::jmin (body.getHeight(), 140.0f)), "STOPPED", status.getProperty ("error", "").toString(), neo::bad);
        body.removeFromTop (12.0f);
    }
    // progress: what Overlord said it did, newest last, with checks
    if (auto* lines = status.getProperty ("progress", {}).getArray())
    {
        const int n = lines->size();
        for (int i = 0; i < n && body.getHeight() > 34.0f; ++i)
        {
            auto line = (*lines)[i].toString();
            if (line.length() > 9 && line[2] == ':' && line[5] == ':') line = line.substring (9);   // "12:01:05 " time stamps
            auto row = body.removeFromTop (38.0f);
            const bool last = i == n - 1 && state == "running";
            if (last)
            {
                const auto c = juce::Point<float> (row.getX() + 8.0f, row.getY() + 10.0f);
                juce::Path arc; arc.addCentredArc (c.x, c.y, 6.0f, 6.0f, spin, 0.0f, juce::MathConstants<float>::pi * 1.4f, true);
                g.setColour (neo::cyan); g.strokePath (arc, juce::PathStrokeType (2.0f));
            }
            else
            {
                juce::Path tick; tick.startNewSubPath (row.getX() + 3.0f, row.getY() + 10.0f); tick.lineTo (row.getX() + 7.0f, row.getY() + 14.0f); tick.lineTo (row.getX() + 14.0f, row.getY() + 5.0f);
                g.setColour (neo::good); g.strokePath (tick, juce::PathStrokeType (2.0f));
            }
            g.setColour (last ? neo::text : neo::textDim); g.setFont (neo::font (12.5f));
            g.drawFittedText (line, row.withTrimmedLeft (24.0f).toNearestInt(), juce::Justification::topLeft, 2, 0.85f);
        }
    }
    if (state == "running")
    {   // a sweeping progress bar over the buttons
        auto bar = getLocalBounds().toFloat().reduced (16.0f, 0).withHeight (4.0f).withY ((float) stopButton.getY() - 16.0f);
        g.setColour (neo::well); g.fillRoundedRectangle (bar, 2.0f);
        const float w = bar.getWidth() * 0.35f, x = bar.getX() + (bar.getWidth() - w) * (0.5f + 0.5f * std::sin (spin * 0.6f));
        g.setGradientFill (juce::ColourGradient (neo::purple, x, 0, neo::cyan, x + w, 0, false));
        g.fillRoundedRectangle (juce::Rectangle<float> (x, bar.getY(), w, bar.getHeight()), 2.0f);
    }
}

//==============================================================================
StageStrip::StageStrip (juce::AudioProcessorValueTreeState& s)
{
    struct Def { const char* id; const char* label; const char* stage; juce::Colour c0, c1; const char* tip; };
    const Def defs[] {
        { "frk_amount", "AMOUNT", "DYNAMIC EQ", neo::teal, neo::cyan, "How hard the DYNAMIC EQ's bands move when a range jumps out (Mix Bus sets the bands)." },
        { "cut_mix", "CLIP", "CLIPPER", neo::cyan, neo::blue, "How much of the clipped signal goes through: the CLIPPER shaves the peaks that stick out." },
        { "cut_ceilingDb", "CEILING", "CLIPPER", neo::blue, neo::purple, "Where the CLIPPER starts shaving." },
        { "dom_discipline", "GLUE", "GLUE", neo::purple, neo::magenta, "The GLUE's bus compression: holds the mix together." },
        { "dom_saturation", "COLOUR", "GLUE", neo::magenta, neo::amber, "The GLUE's saturation: warmth and density." },
        { "dom_outputDb", "OUTPUT", "GLUE", neo::amber, neo::teal, "The GLUE's output into its ceiling: the loudness." } };
    for (auto& d : defs)
    {
        Gauge gg;
        gg.label = d.label; gg.stage = d.stage;
        gg.slider = std::make_unique<juce::Slider> (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
        gg.slider->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 90, 18);
        gg.slider->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        gg.slider->setColour (juce::Slider::textBoxTextColourId, neo::text);
        gg.slider->getProperties().set ("accent0", (juce::int64) d.c0.getARGB());
        gg.slider->getProperties().set ("accent1", (juce::int64) d.c1.getARGB());
        gg.slider->setTooltip (d.tip);
        addAndMakeVisible (*gg.slider);
        gg.att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (s, d.id, *gg.slider);
        gauges.push_back (std::move (gg));
    }
}

void StageStrip::resized()
{
    const float cw = (float) getWidth() / (float) gauges.size();
    for (size_t i = 0; i < gauges.size(); ++i)
        gauges[i].slider->setBounds (juce::Rectangle<int> ((int) (cw * (float) i), 16, (int) cw, getHeight() - 34).reduced (10, 0));
}

void StageStrip::paint (juce::Graphics& g)
{
    const float cw = (float) getWidth() / (float) gauges.size();
    juce::String last;
    for (size_t i = 0; i < gauges.size(); ++i)
    {
        const auto col = juce::Rectangle<float> (cw * (float) i, 0, cw, (float) getHeight());
        if (gauges[i].stage != last)
        {
            g.setColour (neo::textDim); g.setFont (neo::caps (9.5f));
            g.drawText (gauges[i].stage, col.withHeight (14.0f).withTrimmedLeft (10.0f).toNearestInt(), juce::Justification::centredLeft);
            last = gauges[i].stage;
        }
        g.setColour (neo::text); g.setFont (neo::caps (10.5f));
        g.drawText (gauges[i].label, col.withTop ((float) getHeight() - 16.0f).toNearestInt(), juce::Justification::centred);
    }
}
