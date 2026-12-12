#include "PluginEditor.h"
#include <map>


namespace pal
{
const juce::Colour ironDark  { 0xff1d1815 };
const juce::Colour iron      { 0xff3a322c };
const juce::Colour rustDeep  { 0xff4a1d0c };
const juce::Colour rust      { 0xff9a4518 };
const juce::Colour rustLight { 0xffc0702a };
const juce::Colour paint     { 0xffd6c7a6 };   // dirty cream stencil paint
const juce::Colour paintDim  { 0xffa8997c };
const juce::Colour signal    { 0xffd2452a };   // rusty red for active things
const juce::Colour signalHot { 0xffff6a3d };
const juce::Colour hazard    { 0xffc99a22 };   // worn safety yellow
const juce::Colour screen    { 0xff0c0a08 };
const juce::Colour leather   { 0xff4a1a16 };   // worn oxblood leather
const juce::Colour leatherDark { 0xff1c0a08 };
}

//==============================================================================
namespace tex
{
inline float hash (int x, int y, int seed)
{
    uint32_t h = (uint32_t) x * 374761393u + (uint32_t) y * 668265263u + (uint32_t) seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (float) (h & 0xffffffu) / 16777215.0f;
}
inline float smooth (float t) { return t * t * (3.0f - 2.0f * t); }
inline float smoothstep (float a, float b, float x) { return smooth (juce::jlimit (0.0f, 1.0f, (x - a) / (b - a))); }
inline float vnoise (float x, float y, int seed)
{
    const int xi = (int) std::floor (x), yi = (int) std::floor (y);
    const float fx = x - (float) xi, fy = y - (float) yi;
    const float a = hash (xi, yi, seed), b = hash (xi + 1, yi, seed), c = hash (xi, yi + 1, seed), d = hash (xi + 1, yi + 1, seed);
    const float u = smooth (fx), v = smooth (fy);
    return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
}
inline float fbm (float x, float y, int seed, int octaves)
{
    float s = 0, amp = 0.5f, f = 1, norm = 0;
    for (int i = 0; i < octaves; ++i) { s += amp * vnoise (x * f, y * f, seed + i * 31); norm += amp; f *= 2.03f; amp *= 0.5f; }
    return s / norm;
}
struct RGB { float r, g, b; };
inline RGB rgb (juce::Colour c) { return { c.getFloatRed(), c.getFloatGreen(), c.getFloatBlue() }; }
inline RGB mix (RGB a, RGB b, float t) { return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t }; }
inline RGB mul (RGB a, float k) { return { a.r * k, a.g * k, a.b * k }; }

inline RGB rustAt (float x, float y, float rustBias, int seed)
{
    const float n      = fbm (x / 170.0f, y / 170.0f, seed, 4);
    const float detail = fbm (x / 36.0f, y / 36.0f, seed + 7, 3);
    const float fine   = vnoise (x / 7.0f, y / 7.0f, seed + 13);
    const float mask   = smoothstep (0.45f, 0.62f, n + (detail - 0.5f) * 0.35f + rustBias);
    RGB base = mix (rgb (pal::ironDark), rgb (pal::iron), detail);
    RGB r    = mix (rgb (pal::rustDeep), rgb (pal::rust), fbm (x / 20.0f, y / 20.0f, seed + 3, 2));
    if (fine > 0.72f) r = mix (r, rgb (pal::rustLight), (fine - 0.72f) * 2.5f);
    return mix (base, r, mask);
}

// Paint-chip a rendered image: knock out chunks of alpha with noise, plus grain.
inline void distress (juce::Image& img, float scale, float wear, int seed)
{
    juce::Image::BitmapData bd (img, juce::Image::BitmapData::readWrite);
    for (int y = 0; y < bd.height; ++y)
        for (int x = 0; x < bd.width; ++x)
        {
            auto c = bd.getPixelColour (x, y);
            if (c.getAlpha() == 0) continue;
            const float n = fbm ((float) x / (7.0f * scale), (float) y / (7.0f * scale), seed, 3);
            const float chip = n < wear ? 0.08f : 1.0f;
            const float grain = 0.7f + 0.3f * hash (x, y, seed + 99);
            bd.setPixelColour (x, y, c.withMultipliedAlpha (chip * grain));
        }
}

inline juce::Font stencil (float size) { return juce::Font (juce::FontOptions ("Impact", size, juce::Font::plain)); }
inline juce::Font plainBold (float size) { return juce::Font (juce::FontOptions (size, juce::Font::bold)); }

inline juce::Image distressedText (const juce::String& text, int w, int h, juce::Font font, juce::Colour col,
                                   juce::Justification just, float scale, float wear, int seed, float kerning = 0.0f)
{
    juce::Image img (juce::Image::ARGB, juce::roundToInt ((float) w * scale), juce::roundToInt ((float) h * scale), true);
    {
        juce::Graphics g (img);
        g.addTransform (juce::AffineTransform::scale (scale));
        g.setColour (col);
        g.setFont (font.withExtraKerningFactor (kerning));
        g.drawFittedText (text, 0, 0, w, h, just, 1, 0.55f);   // squeeze rather than clip if the font runs wide
    }
    distress (img, scale, wear, seed);
    return img;
}
} // namespace tex


//==============================================================================
// The Castle Danger crest: a castle silhouette under a blood moon, on a riveted iron medallion.
static void drawCastleCrest (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto c = r.getCentre();
    const float R = std::min (r.getWidth(), r.getHeight()) * 0.5f;

    // iron ring
    g.setColour (juce::Colours::black.withAlpha (0.6f)); g.fillEllipse (r.translated (1.5f, 2.5f));
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff6a5a4c), c.x - R * 0.6f, c.y - R * 0.8f, juce::Colour (0xff1a1410), c.x + R, c.y + R, true));
    g.fillEllipse (r);
    g.setColour (pal::rust.withAlpha (0.55f)); g.drawEllipse (r.reduced (1.0f), 1.6f);
    for (int i = 0; i < 8; ++i)
    {
        const float a = (float) i / 8.0f * juce::MathConstants<float>::twoPi + 0.39f;
        const float rx = c.x + std::cos (a) * R * 0.88f, ry = c.y + std::sin (a) * R * 0.88f;
        g.setColour (juce::Colour (0xff8a7a68)); g.fillEllipse (rx - 1.8f, ry - 1.8f, 3.6f, 3.6f);
        g.setColour (juce::Colours::black.withAlpha (0.5f)); g.drawEllipse (rx - 1.8f, ry - 1.8f, 3.6f, 3.6f, 0.6f);
    }

    // night sky + blood moon
    const auto inner = r.reduced (R * 0.2f);
    const float ir = inner.getWidth() * 0.5f;
    juce::Graphics::ScopedSaveState ss (g);
    juce::Path clip; clip.addEllipse (inner);
    g.reduceClipRegion (clip);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a0c08), c.x, inner.getY(), juce::Colour (0xff080505), c.x, inner.getBottom(), false));
    g.fillEllipse (inner);
    const juce::Rectangle<float> moon (c.x - ir * 0.55f, inner.getY() + ir * 0.12f, ir * 1.1f, ir * 1.1f);
    juce::DropShadow (pal::signalHot.withAlpha (0.55f), (int) (ir * 0.45f), {}).drawForPath (g, [&] { juce::Path p; p.addEllipse (moon); return p; }());
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xffff7a4a), moon.getX() + moon.getWidth() * 0.35f, moon.getY() + moon.getHeight() * 0.3f,
                                             juce::Colour (0xff8a1408), moon.getRight(), moon.getBottom(), true));
    g.fillEllipse (moon);
    g.setColour (juce::Colour (0x40400000));
    g.fillEllipse (moon.getX() + moon.getWidth() * 0.55f, moon.getY() + moon.getHeight() * 0.25f, moon.getWidth() * 0.16f, moon.getWidth() * 0.16f);
    g.fillEllipse (moon.getX() + moon.getWidth() * 0.25f, moon.getY() + moon.getHeight() * 0.55f, moon.getWidth() * 0.12f, moon.getWidth() * 0.12f);

    // castle silhouette
    const float x0 = inner.getX(), y0 = inner.getY(), w = inner.getWidth(), h = inner.getHeight();
    auto X = [&] (float f) { return x0 + f * w; };
    auto Y = [&] (float f) { return y0 + f * h; };
    juce::Path castle;
    auto tower = [&] (float l, float rgt, float top, int merlons)
    {
        castle.addRectangle (X (l), Y (top), X (rgt) - X (l), Y (1.05f) - Y (top));
        const float mw = (rgt - l) / (float) (merlons * 2 - 1);
        for (int i = 0; i < merlons; ++i)
            castle.addRectangle (X (l + (float) i * 2.0f * mw), Y (top - 0.06f), X (l + mw) - X (l), Y (0.06f) - Y (0.0f) + 0.5f);
    };
    tower (0.08f, 0.30f, 0.50f, 3);           // left tower
    tower (0.70f, 0.92f, 0.50f, 3);           // right tower
    tower (0.38f, 0.62f, 0.36f, 3);           // keep
    tower (0.30f, 0.70f, 0.64f, 5);           // curtain wall
    castle.addTriangle (X (0.08f), Y (0.44f), X (0.19f), Y (0.27f), X (0.30f), Y (0.44f));   // spires
    castle.addTriangle (X (0.70f), Y (0.44f), X (0.81f), Y (0.27f), X (0.92f), Y (0.44f));
    castle.setUsingNonZeroWinding (true);
    g.setColour (juce::Colour (0xff070505)); g.fillPath (castle);
    // gate + lit windows
    juce::Path gate;
    gate.addRectangle (X (0.44f), Y (0.84f), X (0.56f) - X (0.44f), Y (0.2f) - Y (0.0f));
    gate.addEllipse (X (0.44f), Y (0.79f), X (0.56f) - X (0.44f), Y (0.1f) - Y (0.0f));
    g.setColour (juce::Colour (0xff2a0c06)); g.fillPath (gate);
    g.setColour (pal::signalHot.withAlpha (0.9f));
    for (auto p : { juce::Point<float> (0.19f, 0.62f), { 0.81f, 0.62f }, { 0.5f, 0.5f } })
        g.fillRect (X (p.x) - w * 0.018f, Y (p.y), w * 0.036f, h * 0.07f);
}

//==============================================================================
MakaraLookAndFeel::MakaraLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, pal::paintDim);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxHighlightColourId, pal::rust.withAlpha (0.6f));
    setColour (juce::Label::textColourId, pal::paintDim);
    setColour (juce::ComboBox::textColourId, pal::paint);
    setColour (juce::ComboBox::arrowColourId, pal::signal);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff1a1411));
    setColour (juce::PopupMenu::textColourId, pal::paint);
    setColour (juce::PopupMenu::headerTextColourId, pal::rustLight);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, pal::rust);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour (juce::TextButton::textColourOffId, pal::paint);
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0f0b09));
    setColour (juce::TextEditor::textColourId, pal::paint);
    setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff5a3420));
    setColour (juce::TextEditor::focusedOutlineColourId, pal::rustLight);
    setColour (juce::TextEditor::highlightColourId, pal::rust.withAlpha (0.6f));
    setColour (juce::CaretComponent::caretColourId, pal::signalHot);

    setColour (juce::AlertWindow::backgroundColourId, juce::Colour (0xff1a1411));
    setColour (juce::AlertWindow::textColourId, pal::paint);
    setColour (juce::AlertWindow::outlineColourId, pal::rust);
    setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0f0b09));
    setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff6a3a20));

    rustDisc = juce::Image (juce::Image::ARGB, 128, 128, true);
    juce::Image::BitmapData bd (rustDisc, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < 128; ++y)
        for (int x = 0; x < 128; ++x)
        {
            const float n = tex::fbm ((float) x / 22.0f, (float) y / 22.0f, 501, 4);
            const float a = tex::smoothstep (0.5f, 0.7f, n);
            const auto c = tex::rustAt ((float) x * 2.0f, (float) y * 2.0f, 0.3f, 777);
            bd.setPixelColour (x, y, juce::Colour::fromFloatRGBA (c.r, c.g, c.b, a * 0.85f));
        }
}

juce::Font MakaraLookAndFeel::getComboBoxFont (juce::ComboBox&) { return tex::plainBold (13.0f); }
juce::Font MakaraLookAndFeel::getTextButtonFont (juce::TextButton&, int h) { return tex::stencil (juce::jmin (15.0f, (float) h * 0.62f)).withExtraKerningFactor (0.08f); }

void MakaraLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool hi, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    if (b.getProperties()["red"])   // the main action: blood-red plate
    {
        g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRoundedRectangle (r.translated (1.0f, 1.5f), 3.0f);
        g.setGradientFill (juce::ColourGradient (down ? juce::Colour (0xff6e0a10) : juce::Colour (hi ? 0xffe0333b : 0xffd82a2f), 0, r.getY(),
                                                 juce::Colour (down ? 0xff4a0608 : 0xff6e0a10), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (juce::Colours::black.withAlpha (0.7f)); g.drawRoundedRectangle (r, 3.0f, 1.2f);
        return;
    }
    g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRoundedRectangle (r.translated (1.0f, 1.5f), 3.0f);
    g.setGradientFill (juce::ColourGradient (down ? pal::rustDeep : juce::Colour (0xff3a2a20), 0, r.getY(),
                                             down ? juce::Colour (0xff2a120a) : juce::Colour (0xff17110e), 0, r.getBottom(), false));
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (hi ? pal::rustLight : juce::Colour (0xff6a3a20)); g.drawRoundedRectangle (r, 3.0f, 1.2f);
}

void MakaraLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (juce::Colour (0xff0f0b09)); g.fillRoundedRectangle (r, 3.0f);
    g.setColour (box.isMouseOver (true) ? pal::rustLight : juce::Colour (0xff6a3a20)); g.drawRoundedRectangle (r, 3.0f, 1.2f);
    juce::Path arrow; const float ax = (float) w - 16.0f, ay = (float) h * 0.5f;
    arrow.addTriangle (ax - 5, ay - 3, ax + 5, ay - 3, ax, ay + 4);
    g.setColour (pal::signal); g.fillPath (arrow);
}

void MakaraLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                        float startAngle, float endAngle, juce::Slider& s)
{
    auto b = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3.0f);
    const float r = std::min (b.getWidth(), b.getHeight()) * 0.5f;
    const auto c = b.getCentre();
    const float angle = startAngle + pos * (endAngle - startAngle);
    const float thick = juce::jmax (2.5f, r * 0.11f);
    const float alpha = s.isEnabled() ? 1.0f : 0.3f;

    // tick marks stamped round the dial
    g.setColour (pal::paintDim.withAlpha (0.45f * alpha));
    for (int i = 0; i <= 10; ++i)
    {
        const float a = startAngle + (float) i / 10.0f * (endAngle - startAngle) - juce::MathConstants<float>::halfPi;
        const float r1 = r + 1.0f, r0 = r - (i % 5 == 0 ? 5.0f : 3.0f);
        g.drawLine (c.x + std::cos (a) * r0, c.y + std::sin (a) * r0, c.x + std::cos (a) * r1, c.y + std::sin (a) * r1, i % 5 == 0 ? 1.4f : 0.9f);
    }

    const float ar = r - thick - 4.0f;
    juce::Path track; track.addCentredArc (c.x, c.y, ar, ar, 0, startAngle, endAngle, true);
    g.setColour (juce::Colour (0xff120e0c).withAlpha (alpha)); g.strokePath (track, juce::PathStrokeType (thick + 2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (juce::Colour (0xff3a2418).withAlpha (alpha)); g.strokePath (track, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    juce::Path val; val.addCentredArc (c.x, c.y, ar, ar, 0, startAngle, angle, true);
    const auto arcCol = (s.isMouseOverOrDragging() ? pal::signalHot : pal::signal).withAlpha (alpha);
    g.setColour (arcCol.withAlpha (0.25f * alpha));
    g.strokePath (val, juce::PathStrokeType (thick + 4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (arcCol);
    g.strokePath (val, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float br = ar - thick * 1.4f;
    if (br < 4.0f) return;
    const juce::Rectangle<float> body (c.x - br, c.y - br, br * 2, br * 2);
    g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillEllipse (body.translated (1.5f, 2.5f));
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff6a5a4c).withAlpha (alpha), c.x - br * 0.5f, c.y - br * 0.7f,
                                             juce::Colour (0xff17120f), c.x + br * 0.6f, c.y + br, true));
    g.fillEllipse (body);
    {
        juce::Graphics::ScopedSaveState ss (g);
        juce::Path clip; clip.addEllipse (body);
        g.reduceClipRegion (clip);
        const float off = (float) (((juce::uint64) (juce::pointer_sized_int) &s >> 4) % 64);
        g.setOpacity (0.9f * alpha);
        g.drawImage (rustDisc, body.expanded (br * 0.4f).translated (-off * 0.3f, off * 0.2f), juce::RectanglePlacement::stretchToFit);
    }
    g.setColour (juce::Colour (0xff0f0b09).withAlpha (0.8f));
    for (int i = 0; i < 32; ++i)
    {
        const float a = (float) i / 32.0f * juce::MathConstants<float>::twoPi;
        g.drawLine (c.x + std::cos (a) * br * 0.87f, c.y + std::sin (a) * br * 0.87f,
                    c.x + std::cos (a) * br, c.y + std::sin (a) * br, 1.0f);
    }
    g.setColour (juce::Colour (0xff0b0807)); g.drawEllipse (body, 1.2f);

    juce::Path p; p.addRoundedRectangle (-1.8f, -br * 0.92f, 3.6f, br * 0.6f, 1.2f);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillPath (p, juce::AffineTransform::rotation (angle).translated (c.x + 0.8f, c.y + 1.0f));
    g.setColour (pal::paint.withAlpha (alpha));
    g.fillPath (p, juce::AffineTransform::rotation (angle).translated (c));
}


namespace colours   // eyes, dialogs and FX-rack accents (rusty-family values; the eyes keep their hellfire)
{
const juce::Colour blood    { 0xffb3141c };
const juce::Colour bloodHot { 0xffff3b22 };
const juce::Colour ember    { 0xffff7a1a };
const juce::Colour bone     { 0xffd6c7a6 };
const juce::Colour ash      { 0xffa8997c };
const juce::Colour edge     { 0xff5a3420 };
}

static juce::Font font (float size, bool bold = false)
{
    return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
}

//==============================================================================
// THE MAKARA: the sea-beast's head in the porthole. Its jaws snap open on every hit, its eye glows with the
// level, and its curled snout sways in the murk.
void MakaraJaws::update (float level, float dt)
{
    time += dt;
    glow += ((0.25f + std::min (1.0f, level * 3.0f) * 0.75f) - glow) * 0.15f;
    const float db = juce::Decibels::gainToDecibels (level, -80.0f);
    if (db > lastDb + 5.0f && db > -40.0f) snap = std::min (1.0f, 0.4f + (db + 40.0f) / 40.0f);   // a hit: jaws fly open
    lastDb = db;
    snap *= 0.82f;
    const float idle = 0.06f + 0.04f * std::sin (time * 1.3f);
    jaw += (std::max (idle, snap) - jaw) * (snap > jaw ? 0.6f : 0.25f);
    blinkTimer -= dt;
    if (blinkPhase < 0 && blinkTimer <= 0) { blinkPhase = 0; blinkTimer = 3.0f + rnd.nextFloat() * 5.0f; }
    if (blinkPhase >= 0) { blinkPhase += dt / 0.25f; if (blinkPhase >= 1.0f) blinkPhase = -1.0f; }
    repaint();
}

void MakaraJaws::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    const float W = b.getWidth(), H = b.getHeight();
    const float sway = std::sin (time * 0.8f) * 2.0f, bob = std::sin (time * 0.6f) * 1.5f;
    auto P = [&] (float fx, float fy) { return juce::Point<float> (b.getX() + fx * W + sway * fx, b.getY() + fy * H + bob); };

    // rising bubbles
    juce::Random br (11);
    for (int i = 0; i < 9; ++i)
    {
        const float x = b.getX() + br.nextFloat() * W, speed = 8.0f + br.nextFloat() * 10.0f, r = 1.0f + br.nextFloat() * 2.2f;
        const float y = b.getBottom() - std::fmod (time * speed + br.nextFloat() * H, H + 10.0f);
        g.setColour (pal::paint.withAlpha (0.12f)); g.drawEllipse (x, y, r * 2, r * 2, 0.8f);
    }

    const auto hinge = P (0.34f, 0.56f);
    const float angle = 0.05f + jaw * 0.42f;   // lower jaw swings down round the hinge
    const auto rot = juce::AffineTransform::rotation (angle, hinge.x, hinge.y);

    // spined fin along the back of the head
    {
        juce::Path fin;
        fin.startNewSubPath (P (0.02f, 0.62f));
        for (int i = 0; i < 6; ++i)
        {
            const float x0 = 0.02f + (float) i * 0.055f;
            fin.lineTo (P (x0 + 0.01f, 0.08f + 0.05f * (float) (i % 2) + 0.02f * std::sin (time * 2.0f + (float) i)));
            fin.lineTo (P (x0 + 0.05f, 0.36f));
        }
        fin.lineTo (P (0.36f, 0.30f));
        fin.lineTo (P (0.30f, 0.62f));
        fin.closeSubPath();
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff5a1a10), hinge.x, b.getY(), juce::Colour (0xff1a0806), b.getX(), b.getBottom(), false));
        g.fillPath (fin);
        g.setColour (pal::rust.withAlpha (0.45f)); g.strokePath (fin, juce::PathStrokeType (1.0f));
    }

    // the throat / inside of the mouth: dark red, glowing with the level
    {
        juce::Path mouth;
        mouth.startNewSubPath (hinge);
        mouth.lineTo (P (0.90f, 0.50f));
        mouth.lineTo (P (0.88f, 0.58f).transformedBy (rot));
        mouth.closeSubPath();
        g.setGradientFill (juce::ColourGradient (pal::signalHot.withAlpha (0.35f + 0.5f * glow), hinge.x, hinge.y,
                                                 juce::Colour (0xff200404), P (0.9f, 0.55f).x, hinge.y, false));
        g.fillPath (mouth);
    }

    auto teeth = [&] (juce::Point<float> a, juce::Point<float> c, int n, float len, bool down, const juce::AffineTransform& t)
    {
        juce::Path p;
        for (int i = 0; i < n; ++i)
        {
            const float u0 = (float) i / (float) n, u1 = (float) (i + 1) / (float) n, um = 0.5f * (u0 + u1);
            const auto q0 = a + (c - a) * u0, q1 = a + (c - a) * u1, qm = a + (c - a) * um;
            const float l = len * (0.6f + 0.4f * std::sin (um * 3.14159f)) * (i % 3 == 1 ? 1.35f : 1.0f);
            p.addTriangle (q0, q1, qm.translated (0, down ? l : -l));
        }
        p.applyTransform (t);
        g.setColour (juce::Colour (0xffd8ccae)); g.fillPath (p);
        g.setColour (juce::Colour (0xff3a2418)); g.strokePath (p, juce::PathStrokeType (0.6f));
    };

    // lower jaw
    {
        juce::Path lj;
        lj.startNewSubPath (P (0.22f, 0.60f));
        lj.lineTo (hinge);
        lj.quadraticTo (P (0.62f, 0.58f), P (0.88f, 0.58f));
        lj.quadraticTo (P (0.92f, 0.62f), P (0.86f, 0.68f));
        lj.quadraticTo (P (0.55f, 0.80f), P (0.24f, 0.86f));
        lj.quadraticTo (P (0.14f, 0.80f), P (0.22f, 0.60f));
        lj.closeSubPath();
        teeth (P (0.40f, 0.58f), P (0.85f, 0.58f), 9, H * 0.10f, false, rot);
        lj.applyTransform (rot);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff6a2a18), hinge.x, hinge.y, juce::Colour (0xff1c0906), hinge.x, b.getBottom(), false));
        g.fillPath (lj);
        g.setColour (juce::Colour (0xff0e0403)); g.strokePath (lj, juce::PathStrokeType (1.6f));
        g.setColour (pal::rust.withAlpha (0.4f)); g.strokePath (lj, juce::PathStrokeType (0.8f));
    }

    // upper jaw and skull, with the snout curling up into a spiral at the tip
    {
        juce::Path head;
        head.startNewSubPath (P (0.10f, 0.66f));
        head.quadraticTo (P (0.12f, 0.24f), P (0.32f, 0.20f));            // back of the skull
        head.quadraticTo (P (0.40f, 0.10f), P (0.48f, 0.22f));            // brow ridge
        head.quadraticTo (P (0.66f, 0.30f), P (0.82f, 0.32f));            // snout top
        head.quadraticTo (P (0.90f, 0.22f), P (0.86f, 0.12f));            // curling up...
        head.quadraticTo (P (0.80f, 0.04f), P (0.75f, 0.12f));
        head.quadraticTo (P (0.73f, 0.20f), P (0.80f, 0.20f));            // ...into a spiral
        head.quadraticTo (P (0.86f, 0.20f), P (0.84f, 0.14f));
        head.quadraticTo (P (0.96f, 0.30f), P (0.93f, 0.46f));            // snout tip
        head.quadraticTo (P (0.92f, 0.52f), P (0.88f, 0.50f));
        head.quadraticTo (P (0.60f, 0.52f), hinge);                        // the upper jaw line
        head.quadraticTo (P (0.24f, 0.62f), P (0.10f, 0.66f));
        head.closeSubPath();
        teeth (P (0.40f, 0.53f), P (0.87f, 0.50f), 10, H * 0.11f, true, {});
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff8a3a1c), P (0.5f, 0.15f).x, P (0.5f, 0.15f).y,
                                                 juce::Colour (0xff240a06), P (0.3f, 0.6f).x, P (0.3f, 0.6f).y, false));
        g.fillPath (head);
        // scales
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (head);
            g.setColour (juce::Colour (0xff1a0804).withAlpha (0.55f));
            for (int row = 0; row < 7; ++row)
                for (int col = 0; col < 16; ++col)
                {
                    const auto c = P (0.10f + (float) col * 0.055f + (row % 2) * 0.027f, 0.18f + (float) row * 0.065f);
                    g.drawEllipse (c.x - 4.5f, c.y - 3.0f, 9.0f, 6.0f, 0.8f);
                }
            g.setColour (pal::rustLight.withAlpha (0.18f));
            g.fillEllipse (P (0.44f, 0.14f).x, P (0.44f, 0.14f).y, W * 0.22f, H * 0.08f);   // wet sheen on the brow
        }
        g.setColour (juce::Colour (0xff0e0403)); g.strokePath (head, juce::PathStrokeType (1.6f));
        g.setColour (pal::rust.withAlpha (0.5f)); g.strokePath (head, juce::PathStrokeType (0.8f));
        // nostril
        g.setColour (juce::Colour (0xff0a0302)); g.fillEllipse (P (0.88f, 0.38f).x - 3, P (0.88f, 0.38f).y - 1.5f, 6, 3);
    }

    // the eye: ember with a slit pupil
    {
        const auto ec = P (0.42f, 0.33f);
        const float er = H * 0.085f;
        const float open = blinkPhase < 0 ? 1.0f : std::abs (1.0f - 2.0f * blinkPhase);
        juce::Path eyeP; eyeP.addEllipse (ec.x - er * 1.3f, ec.y - er * open, er * 2.6f, er * 2.0f * std::max (0.08f, open));
        juce::DropShadow (pal::signalHot.withAlpha (0.6f * glow), (int) (er * 2.5f), {}).drawForPath (g, eyeP);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffffd06a).withMultipliedBrightness (0.6f + 0.5f * glow), ec.x, ec.y,
                                                 juce::Colour (0xff8a1606), ec.x + er * 1.4f, ec.y, true));
        g.fillPath (eyeP);
        if (open > 0.3f)
        {
            g.setColour (juce::Colour (0xff050202));
            g.fillEllipse (ec.x - er * 0.16f, ec.y - er * 0.85f * open, er * 0.32f, er * 1.7f * open);
        }
        g.setColour (juce::Colour (0xff1a0806)); g.strokePath (eyeP, juce::PathStrokeType (1.4f));
        // heavy brow over it
        juce::Path brow;
        brow.startNewSubPath (ec.x - er * 1.8f, ec.y - er * 0.7f);
        brow.quadraticTo (ec.x, ec.y - er * 2.0f, ec.x + er * 1.9f, ec.y - er * 0.4f);
        g.setColour (juce::Colour (0xff1a0806)); g.strokePath (brow, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

//==============================================================================
// THE DEEP
float DepthsView::xForHz (float hz) const
{
    const auto r = getLocalBounds().toFloat().reduced (8.0f, 6.0f).withTrimmedLeft (22.0f);
    return r.getX() + r.getWidth() * std::log (std::max (20.0f, hz) / 20.0f) / std::log (1000.0f);
}
float DepthsView::yForDb (float db) const
{
    const auto r = getLocalBounds().toFloat().reduced (8.0f, 6.0f).withTrimmedBottom (14.0f);
    return r.getY() + r.getHeight() * (1.0f - (db + 96.0f) / 96.0f);
}

void DepthsView::refresh()
{
    auto& e = proc.engine;
    for (int i = 0; i < makara::Engine::kDisplayPoints; ++i)
    {
        const float a = e.dispIn[(size_t) i].load(), b = e.dispOut[(size_t) i].load(), c = e.dispCut[(size_t) i].load();
        if (! primed) { in[(size_t) i] = a; out[(size_t) i] = b; cut[(size_t) i] = c; }
        else
        {
            in[(size_t) i] += (a - in[(size_t) i]) * 0.5f; out[(size_t) i] += (b - out[(size_t) i]) * 0.5f;
            cut[(size_t) i] += (c - cut[(size_t) i]) * 0.6f;
        }
    }
    primed = true;
    repaint();
}

void DepthsView::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0a0807), 0, b.getY(), juce::Colour (0xff160806), 0, b.getBottom(), false));
    g.fillRoundedRectangle (b, 4.0f);
    const auto plot = b.reduced (8.0f, 6.0f).withTrimmedLeft (22.0f).withTrimmedBottom (14.0f);

    // grid
    g.setFont (tex::plainBold (9.5f));
    for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        const float x = xForHz (hz);
        g.setColour (pal::paint.withAlpha (0.07f)); g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        g.setColour (pal::paintDim.withAlpha (0.6f));
        g.drawText (hz >= 1000 ? juce::String ((int) (hz / 1000)) + "k" : juce::String ((int) hz), juce::Rectangle<float> (x - 20, plot.getBottom() + 1, 40, 12), juce::Justification::centred);
    }
    for (float db : { -84.0f, -72.0f, -60.0f, -48.0f, -36.0f, -24.0f, -12.0f })
    {
        const float y = yForDb (db);
        g.setColour (pal::paint.withAlpha (0.05f)); g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
        g.setColour (pal::paintDim.withAlpha (0.45f));
        g.drawText (juce::String ((int) db), juce::Rectangle<float> (b.getX() + 2, y - 6, 26, 12), juce::Justification::centredRight);
    }

    // cut markers: LOW CUT / HIGH CUT shade, HARSHNESS band
    auto& ap = proc.apvts;
    const bool lcOn = ap.getRawParameterValue ("lowCutOn")->load() > 0.5f;
    if (lcOn)
    {
        const float x = xForHz (ap.getRawParameterValue ("lowCut")->load());
        g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRect (juce::Rectangle<float> (plot.getX(), plot.getY(), x - plot.getX(), plot.getHeight()));
        g.setColour (pal::rust.withAlpha (0.7f)); g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
    }
    if (ap.getRawParameterValue ("harshOn")->load() > 0.5f)
    {
        const float f = ap.getRawParameterValue ("harshFreq")->load(), gr = proc.engine.grHarsh.load();
        const float x0 = xForHz (f / 1.35f), x1 = xForHz (f * 1.35f);
        g.setColour (pal::hazard.withAlpha (0.06f + juce::jlimit (0.0f, 0.25f, gr * 0.04f))); g.fillRect (juce::Rectangle<float> (x0, plot.getY(), x1 - x0, plot.getHeight()));
        g.setColour (pal::hazard.withAlpha (0.7f)); g.setFont (tex::stencil (11.0f));
        g.drawText ("HARSH", juce::Rectangle<float> (x0, plot.getY() + 2, x1 - x0, 12), juce::Justification::centred);
    }

    // spectra
    const int n = makara::Engine::kDisplayPoints;
    auto curve = [&] (const std::array<float, makara::Engine::kDisplayPoints>& v, bool closed)
    {
        juce::Path p;
        for (int i = 0; i < n; ++i)
        {
            const float x = plot.getX() + plot.getWidth() * (float) i / (float) (n - 1);
            const float y = juce::jlimit (plot.getY(), plot.getBottom(), yForDb (v[(size_t) i]));
            if (i == 0) { if (closed) { p.startNewSubPath (x, plot.getBottom()); p.lineTo (x, y); } else p.startNewSubPath (x, y); }
            else p.lineTo (x, y);
        }
        if (closed) { p.lineTo (plot.getRight(), plot.getBottom()); p.closeSubPath(); }
        return p;
    };
    g.setGradientFill (juce::ColourGradient (pal::paint.withAlpha (0.22f), 0, plot.getY(), pal::paint.withAlpha (0.03f), 0, plot.getBottom(), false));
    g.fillPath (curve (in, true));
    g.setColour (pal::paintDim.withAlpha (0.55f)); g.strokePath (curve (in, false), juce::PathStrokeType (1.0f));
    g.setColour (pal::paint.withAlpha (0.95f)); g.strokePath (curve (out, false), juce::PathStrokeType (1.6f));

    // what RING is cutting: blood red, hanging from the top like teeth
    {
        juce::Path p; p.startNewSubPath (plot.getX(), plot.getY());
        const float scale = plot.getHeight() / 36.0f;   // 18 dB of cut = half the height
        for (int i = 0; i < n; ++i)
            p.lineTo (plot.getX() + plot.getWidth() * (float) i / (float) (n - 1), plot.getY() + juce::jmin (plot.getHeight(), -cut[(size_t) i] * scale));
        p.lineTo (plot.getRight(), plot.getY()); p.closeSubPath();
        g.setGradientFill (juce::ColourGradient (pal::signal.withAlpha (0.75f), 0, plot.getY(), pal::signal.withAlpha (0.25f), 0, plot.getY() + plot.getHeight() * 0.5f, false));
        g.fillPath (p);
        g.setColour (pal::signalHot); g.strokePath (p, juce::PathStrokeType (1.2f));
    }
    g.setColour (juce::Colours::black.withAlpha (0.8f)); g.drawRoundedRectangle (b.reduced (0.5f), 4.0f, 1.5f);

    // legend
    g.setFont (tex::stencil (11.5f).withExtraKerningFactor (0.1f));
    auto lg = juce::Rectangle<float> (plot.getRight() - 300, plot.getBottom() - 16, 296, 14);
    g.setColour (pal::paintDim.withAlpha (0.8f)); g.drawText ("IN", lg.removeFromLeft (40), juce::Justification::centredRight);
    lg.removeFromLeft (8);
    g.setColour (pal::paint); g.drawText ("OUT", lg.removeFromLeft (40), juce::Justification::centredLeft);
    g.setColour (pal::signalHot); g.drawText ("RING CUT", lg, juce::Justification::centredLeft);
}

//==============================================================================
// THE ORACLE
OraclePanel::OraclePanel (MakaraProcessor& p) : proc (p)
{
    listenButton.setTooltip ("The Oracle forgets what it heard and starts listening fresh. Use it after you change the mics, the drums or the sampler");
    listenButton.onClick = [this] { proc.cancelLearn(); proc.resetOracle(); justLearned = false; refresh(); };
    learnButton.setTooltip ("Click, then play the drums for about 8 seconds (with a few hits that ring out): Drums sets LOW CUT, GATE, RING, "
                            "TRANSIENT, HARSHNESS, SCULPT, GLUE and CLIP for the SOURCE you picked. Levels are left alone. Click again to cancel");
    learnButton.onClick = [this]
    {
        if (proc.isLearning()) proc.cancelLearn(); else { proc.startLearn(); justLearned = false; }
        refresh();
    };
    learnButton.getProperties().set ("red", true);
    addAndMakeVisible (listenButton); addAndMakeVisible (learnButton);
    { const auto chain = proc.readParams(); reading = makara::readOracle (proc.engine.oracle, &chain); }
}

void OraclePanel::resized()
{
    auto r = getLocalBounds().reduced (12, 8);
    r.removeFromTop (26);   // title
    statusArea = r.removeFromTop (16);
    r.removeFromTop (6);
    lampArea = r.removeFromTop (56);
    r.removeFromTop (8);
    gainArea = r.removeFromTop (26);
    r.removeFromTop (8);
    auto btns = r.removeFromBottom (30);
    learnButton.setBounds (btns.removeFromRight (btns.getWidth() / 2 - 4));
    btns.removeFromRight (8);
    listenButton.setBounds (btns);
    r.removeFromBottom (8);
    textArea = r;
}

void OraclePanel::refresh()
{
    { const auto chain = proc.readParams(); reading = makara::readOracle (proc.engine.oracle, &chain); }
    if (proc.pollLearn()) { justLearned = true; learnFlash = 1.0f; autoSetDoneUntil = juce::Time::getMillisecondCounter() + 4000; }
    learnFlash *= 0.9f;
    learnButton.setButtonText (proc.isLearning() ? "LISTENING... " + juce::String (juce::roundToInt (proc.learnProgress() * 100)) + "%"
                             : juce::Time::getMillisecondCounter() < autoSetDoneUntil ? "AUTO-SET DONE" : "AUTO-SET");
    repaint();
}

void OraclePanel::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    // title
    g.setColour (pal::signalHot); g.setFont (tex::stencil (18.0f).withExtraKerningFactor (0.14f));
    g.drawText ("THE ORACLE", b.reduced (14, 6).removeFromTop (26), juce::Justification::centredLeft);
    g.setColour (pal::paintDim); g.setFont (tex::plainBold (9.5f));
    g.drawText ("ADVICE FOR YOUR " + juce::String (makara::sourceName (proc.readParams().source)).toUpperCase(), b.reduced (14, 6).removeFromTop (26), juce::Justification::centredRight);

    // status line
    juce::String status;
    if (proc.isLearning()) status = "AUTO-SET: keep the drums playing... " + juce::String (reading.seconds, 1) + " / " + juce::String ((int) MakaraProcessor::kLearnSeconds) + " s heard";
    else if (! reading.enough) status = reading.seconds < 0.05f ? "Listening. Play the drums (a few bars, with some hits that ring out)." : "Listening... " + juce::String (reading.hits) + " hits, " + juce::String (reading.seconds, 1) + " s heard";
    else status = "Heard " + juce::String (reading.hits) + " hits, " + juce::String (juce::roundToInt (reading.seconds)) + " s" + (justLearned ? "  //  AUTO-SET DONE: the chain is set for your drums" : "");
    g.setColour (justLearned ? pal::hazard : pal::paint.withAlpha (0.85f)); g.setFont (tex::plainBold (11.0f));
    g.drawText (status, statusArea.toFloat(), juce::Justification::centredLeft);

    // lamps, 2 rows of 5
    const int cols = 5;
    for (size_t i = 0; i < reading.checks.size(); ++i)
    {
        const auto& ck = reading.checks[i];
        const int row = (int) i / cols, col = (int) i % cols;
        const float cw = (float) lampArea.getWidth() / cols, ch = (float) lampArea.getHeight() / 2.0f;
        auto cell = juce::Rectangle<float> ((float) lampArea.getX() + (float) col * cw, (float) lampArea.getY() + (float) row * ch, cw, ch).reduced (2.0f);
        g.setColour (juce::Colour (0xff0c0a08)); g.fillRoundedRectangle (cell, 3.0f);
        g.setColour (juce::Colour (0xff3a2418)); g.drawRoundedRectangle (cell, 3.0f, 1.0f);
        const auto col0 = ck.lamp == makara::Lamp::Warn ? pal::signalHot : ck.lamp == makara::Lamp::Caution ? pal::hazard
                        : ck.lamp == makara::Lamp::Ok ? juce::Colour (0xff8fa06a) : juce::Colour (0xff3a2c24);
        auto led = juce::Rectangle<float> (10, 10).withCentre ({ cell.getX() + 11, cell.getCentreY() });
        if (ck.lamp != makara::Lamp::Unknown)
        {
            juce::Path lp; lp.addEllipse (led);
            juce::DropShadow (col0.withAlpha (0.8f), 8, {}).drawForPath (g, lp);
        }
        g.setColour (col0); g.fillEllipse (led);
        g.setColour (juce::Colours::black.withAlpha (0.6f)); g.drawEllipse (led, 1.0f);
        g.setColour (ck.lamp == makara::Lamp::Unknown ? pal::paintDim.withAlpha (0.6f) : pal::paint);
        g.setFont (tex::stencil (12.0f).withExtraKerningFactor (0.06f));
        g.drawFittedText (ck.name, cell.withTrimmedLeft (19).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
    }

    // punch gauge: crest of the hits, against the SQUASH lamp's limits for this source
    {
        auto gr = gainArea.toFloat();
        auto lbl = gr.removeFromLeft (64);
        g.setColour (pal::paintDim); g.setFont (tex::stencil (11.5f).withExtraKerningFactor (0.08f));
        g.drawText ("PUNCH", lbl, juce::Justification::centredLeft);
        auto bar = gr.reduced (0, 6);
        const auto& lim = makara::limitsFor (reading.source);
        const float lo = 0.0f, hi = 24.0f;
        auto xAt = [&] (float v) { return bar.getX() + bar.getWidth() * juce::jlimit (0.0f, 1.0f, (v - lo) / (hi - lo)); };
        g.setColour (juce::Colour (0xff0c0a08)); g.fillRect (bar);
        g.setColour (pal::signal.withAlpha (0.3f)); g.fillRect (bar.withRight (xAt (lim.punchW)));
        g.setColour (pal::hazard.withAlpha (0.25f)); g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xAt (lim.punchW), bar.getY(), xAt (lim.punchC), bar.getBottom()));
        g.setColour (juce::Colour (0xff8fa06a).withAlpha (0.18f)); g.fillRect (bar.withLeft (xAt (lim.punchC)));
        if (reading.enough)
        {
            const float x = xAt (reading.punch);
            g.setColour (pal::paint); g.fillRect (juce::Rectangle<float> (x - 1.5f, bar.getY() - 3, 3, bar.getHeight() + 6));
        }
        g.setColour (juce::Colours::black.withAlpha (0.8f)); g.drawRect (bar, 1.0f);
        g.setColour (pal::paintDim.withAlpha (0.7f)); g.setFont (tex::plainBold (8.5f));
        g.drawText ("SQUASHED", bar.withTrimmedLeft (3), juce::Justification::centredLeft);
        g.drawText ("WIDE OPEN", bar.withTrimmedRight (3), juce::Justification::centredRight);
    }

    // findings: what it heard, and the fix
    {
        auto t = textArea.toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRoundedRectangle (t, 3.0f);
        t = t.reduced (8, 6);
        int shown = 0;
        for (int pass = 0; pass < 2 && shown < 3; ++pass)
            for (auto& ck : reading.checks)
            {
                if (shown >= 3) break;
                const bool want = pass == 0 ? ck.lamp == makara::Lamp::Warn : ck.lamp == makara::Lamp::Caution;
                if (! want || ck.heard.empty()) continue;
                const auto col = pass == 0 ? pal::signalHot : pal::hazard;
                g.setColour (col); g.setFont (tex::plainBold (11.5f));
                g.drawFittedText (juce::String (ck.name) + ": " + ck.heard, t.removeFromTop (16).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
                g.setColour (pal::paint.withAlpha (0.85f)); g.setFont (tex::plainBold (10.5f));
                const auto advice = ck.handled.empty() ? "Try: " + juce::String (ck.fix) : juce::String (ck.handled) + " For a cleaner start, " + juce::String (ck.atSource.empty() ? ck.fix : ck.atSource);
                g.drawFittedText (advice, t.removeFromTop (28).toNearestInt(), juce::Justification::topLeft, 2, 0.85f);
                t.removeFromTop (3);
                ++shown;
            }
        if (shown == 0)
        {
            g.setColour (pal::paint.withAlpha (0.8f)); g.setFont (tex::plainBold (11.5f));
            juce::String msg;
            if (! reading.enough) msg = "Put Drums on the drum bus or a drum track and set SOURCE to match. Play the drums: the Oracle listens to what comes in and tells you what to fix at the source (mics, tuning, the sampler) before you polish it here.";
            else
            {
                msg = "The drums sound ready for the mix. Nothing to fix at the source.";
                for (auto& ck : reading.checks) if (ck.lamp == makara::Lamp::Ok && ! ck.handled.empty()) msg += "\n" + juce::String (ck.name) + ": " + juce::String (ck.handled);
                for (auto& ck : reading.checks) if (ck.lamp == makara::Lamp::Unknown && ! ck.heard.empty()) { msg += "\n" + juce::String (ck.heard); break; }
            }
            g.drawFittedText (msg, t.toNearestInt(), juce::Justification::topLeft, 6);
        }
    }
    if (learnFlash > 0.02f) { g.setColour (pal::hazard.withAlpha (0.35f * learnFlash)); g.drawRect (b, 3.0f); }
}

//==============================================================================
// EDITOR
MakaraEditor::MakaraEditor (MakaraProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (eye); eye.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (depths);
    addAndMakeVisible (oracle);

    auto plate = [&] (const juce::String& title, std::vector<Knob*> ks, std::vector<PowerButton*> sws, std::atomic<float>* gr = nullptr)
    {
        Plate pl; pl.title = title; pl.knobs = std::move (ks); pl.switches = std::move (sws); pl.gr = gr;
        plates.push_back (std::move (pl));
    };
    plate ("CLEANUP", { makeKnob ("lowCut", "Low Cut"), makeKnob ("gateThr", "Gate"), makeKnob ("gateRange", "Range") },
           { makeSwitch ("lowCutOn", "LOW", "Low cut on / off"), makeSwitch ("gateOn", "GATE", "Gate (bleed tamer) on / off") }, &proc.engine.grGate);
    plate ("RING", { makeKnob ("ringDepth", "Depth"), makeKnob ("ringFocus", "Focus"), makeKnob ("ringSpeed", "Speed") },
           { makeSwitch ("ringOn", "ON", "Ring control on / off") }, &proc.engine.grRing);
    plate ("TRANSIENT", { makeKnob ("attack", "Attack"), makeKnob ("sustain", "Sustain") },
           { makeSwitch ("transOn", "ON", "Transient shaper on / off") });
    plate ("HARSHNESS", { makeKnob ("harshAmount", "Amount"), makeKnob ("harshFreq", "Freq") },
           { makeSwitch ("harshOn", "ON", "Harshness control on / off") }, &proc.engine.grHarsh);
    plate ("SCULPT", { makeKnob ("thump", "Thump"), makeKnob ("box", "Box"), makeKnob ("crack", "Crack"), makeKnob ("air", "Air") },
           { makeSwitch ("sculptOn", "ON", "Sculpt EQ on / off") });
    plate ("GLUE", { makeKnob ("glue", "Glue"), makeKnob ("smash", "Smash") }, { makeSwitch ("glueOn", "ON", "Glue compressor and Smash on / off") }, &proc.engine.grGlue);
    plate ("POLISH", { makeKnob ("clip", "Clip"), makeKnob ("inputDb", "Input"), makeKnob ("mix", "Mix"), makeKnob ("outputDb", "Output") },
           { makeSwitch ("clipOn", "CLIP", "Soft clipper on / off") }, &proc.engine.grClip);
    deltaButton = makeSwitch ("delta", "HEAR REMOVED", "Hear only what GATE, RING and HARSHNESS take out (to check they only remove the nasty bits)");

    sourceBox.addItemList ({ "Kit Bus", "Kick", "Snare", "Toms", "Overheads" }, 1);
    sourceBox.setTooltip ("What Drums is on. It changes what the Oracle listens for and what AUTO-SET does, not the sound by itself");
    addAndMakeVisible (sourceBox);
    sourceAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "source", sourceBox);

    presetBox.onPick = [this] (int id)
    {
        if (id >= kUserIdBase && id - kUserIdBase < userFiles.size())
        {
            if (! proc.loadUserPreset (userFiles[id - kUserIdBase]))
                showMessage ("Couldn't load preset", "That preset file is missing or damaged.");
        }
        else if (id >= 1 && id <= proc.getNumPrograms())
            proc.loadProgram (id - 1);
    };
    presetBox.onChange = [this] { presetBox.onPick (presetBox.getSelectedId()); };
    addAndMakeVisible (presetBox);
    prevButton.onClick = [this] { stepPreset (-1); };
    nextButton.onClick = [this] { stepPreset (1); };
    saveButton.onClick = [this] { promptSave(); };
    deleteButton.onClick = [this] { confirmDelete(); };
    openButton.onClick = [this] { openPresetFolder(); };
   #if JUCE_MAC
    openButton.setTooltip ("Open your user presets folder in Finder, to back up, share or add .makara preset files");
   #else
    openButton.setTooltip ("Open your user presets folder in Explorer, to back up, share or add .makara preset files");
   #endif
    for (auto* b : { &prevButton, &nextButton, &saveButton, &openButton, &deleteButton }) addAndMakeVisible (*b);
    refreshPresetBox();

    addChildComponent (updateBadge);
    mixStrip = std::make_unique<mixfit::MixBusStrip> (proc.apvts, *proc.mix, juce::StringArray { "Drums", "Kick", "Snare" },
        mixfit::MixBusStrip::Look { [] (float sz) { return tex::stencil (sz); }, [] (float sz) { return tex::plainBold (sz); },
                                    pal::signalHot, pal::paintDim, pal::paint, juce::Colour (0xff9aa86a) });
    mixStrip->setLookAndFeel (&lnf);
    addAndMakeVisible (*mixStrip);
    updateBadge.setFont (tex::stencil (13.0f));
    setSize (1480, 740);
    startTimerHz (30);
}

MakaraEditor::~MakaraEditor() {
    if (mixStrip != nullptr) mixStrip->setLookAndFeel (nullptr); setLookAndFeel (nullptr); }

juce::String MakaraEditor::tipFor (const juce::String& id)
{
    static const std::map<juce::String, juce::String> tips {
        { "lowCut", "Low cut (24 dB/oct): clears rumble below this. Kick and kit bus 30-40 Hz, toms 50-70, snare 80-120, overheads 100-200" },
        { "gateThr", "Gate threshold: hits louder than this open the gate. Set it between the bleed and your drum (AUTO-SET does). It looks ahead, so attacks stay whole" },
        { "gateRange", "How far the gate turns the bleed down between hits. 10-15 dB tames it and sounds natural, 30+ shuts it off" },
        { "ringDepth", "How hard RING ducks the overtones that hang on after a hit. It eases off on the hit itself. Watch the red curve in THE DEEP" },
        { "ringFocus", "Low: catches broad, boxy ringing. High: surgical, only narrow singing overtones" },
        { "ringSpeed", "How fast the cuts let go. Slow is smoother, fast keeps more of the drum's own tone" },
        { "attack", "Turn up for more snap and stick on each hit, down to soften the hits" },
        { "sustain", "Turn down for tighter, drier drums (shorter tails and less room), up for bigger, longer ones" },
        { "harshAmount", "Tames cymbal wash and stick clatter in the 3-8 kHz band, only while it jumps out" },
        { "harshFreq", "Centre of the harshness band. AUTO-SET puts it where your drums are harshest" },
        { "thump", "Low-end weight around 65 Hz (kick and floor tom)" },
        { "box", "Cuts the boxy, cardboard area around 450 Hz. Turn up to clean it" },
        { "crack", "Snare crack and beater click around 2.5 kHz" },
        { "air", "Cymbal shimmer and sheen above 10 kHz" },
        { "glue", "Drum-bus compression that follows the playing level: the hits come through, the kit sits together" },
        { "smash", "Blends in a crushed copy of the drums underneath (parallel compression): thicker and louder between the hits" },
        { "clip", "Soft clipper on the peaks: more level and grit, with a ceiling at -1 dBFS" },
        { "inputDb", "Level into Drums (the Oracle always hears the drums' own level)" },
        { "mix", "Blend of the polished drums with the untouched ones" },
        { "outputDb", "Level out of Drums" },
    };
    auto it = tips.find (id);
    return it != tips.end() ? it->second : juce::String();
}

MakaraEditor::Knob* MakaraEditor::makeKnob (const juce::String& id, const juce::String& text)
{
    auto k = std::make_unique<Knob>();
    k->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 74, 17);
    k->slider.setColour (juce::Slider::textBoxTextColourId, pal::paint.withAlpha (0.88f));
    k->slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (0xff3a2418));
    k->slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0x90000000));
    k->slider.setMouseDragSensitivity (220);
    k->label.setText (text.toUpperCase(), juce::dontSendNotification);
    k->label.setJustificationType (juce::Justification::centred);
    k->label.setFont (tex::stencil (14.5f).withExtraKerningFactor (0.1f));
    k->label.setColour (juce::Label::textColourId, pal::paint);
    k->label.setMinimumHorizontalScale (0.6f);
    addAndMakeVisible (k->slider); addAndMakeVisible (k->label);
    k->att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, k->slider);
    k->slider.setTooltip (tipFor (id));
    if (auto* prm = proc.apvts.getParameter (id))
        k->slider.setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
    knobs.push_back (std::move (k));
    return knobs.back().get();
}

PowerButton* MakaraEditor::makeSwitch (const juce::String& id, const juce::String& text, const juce::String& tip)
{
    auto b = std::make_unique<PowerButton> (text);
    b->setTooltip (tip);
    addAndMakeVisible (*b);
    switchAtts.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, id, *b));
    switches.push_back (std::move (b));
    return switches.back().get();
}

void MakaraEditor::layoutPlate (Plate& pl, juce::Rectangle<int> area)
{
    pl.bounds = area;
    auto title = area.reduced (10, 5).removeFromTop (24);
    // CLEANUP: its switches sit over their own knobs, as the knobs' labels; other plates have one in the title bar
    const bool perKnob = pl.title == "CLEANUP";
    if (! perKnob)
        for (int i = (int) pl.switches.size() - 1; i >= 0; --i)
        {
            pl.switches[(size_t) i]->setBounds (title.removeFromRight (juce::jmax (46, 30 + 10 * pl.switches[(size_t) i]->getButtonText().length())).reduced (0, 2));
            title.removeFromRight (4);
        }
    pl.grBar = {};
    if (pl.gr != nullptr) pl.grBar = { area.getX() + 14, area.getY() + 30, area.getWidth() - 28, 5 };
    auto inner = area.reduced (10, 6).withTrimmedTop (pl.gr != nullptr ? 34 : 26);
    if (pl.title == "POLISH") { meterArea = inner.removeFromRight (48); inner.removeFromRight (4); }
    const int w = inner.getWidth() / (int) pl.knobs.size();
    for (size_t i = 0; i < pl.knobs.size(); ++i)
    {
        auto* k = pl.knobs[i];
        auto cell = inner.removeFromLeft (w);
        auto lab = cell.removeFromTop (18);
        if (perKnob && i < pl.switches.size()) { pl.switches[i]->setBounds (lab.expanded (0, 2).reduced (1, 0)); k->label.setVisible (false); }
        else k->label.setBounds (lab);
        k->slider.setBounds (cell);
    }
}

void MakaraEditor::resized()
{
    const int W = getWidth();
    eyeWell    = { 14, 10, 262, 100 };
    eye.setBounds (eyeWell.reduced (3, 2));
    logoArea   = { 292, 8, 330, 70 };
    badgeArea  = { 636, 14, 262, 88 };
    crestArea  = { 644, 20, 76, 76 };
    updateBadge.setBounds (crestArea.getRight() + 6, badgeArea.getY() + 57, badgeArea.getRight() - crestArea.getRight() - 14, 18);
    sourceArea = { 912, 14, 170, 88 };
    sourceBox.setBounds (sourceArea.getX(), 36, sourceArea.getWidth(), 28);
    presetArea = { sourceArea.getRight() + 14, 14, W - sourceArea.getRight() - 28, 88 };
    presetBox.setBounds (presetArea.getX(), 36, presetArea.getWidth(), 28);
    {
        auto row = juce::Rectangle<int> (presetArea.getX(), 72, presetArea.getWidth(), 28);
        prevButton.setBounds (row.removeFromLeft (30)); row.removeFromLeft (4);
        nextButton.setBounds (row.removeFromLeft (30)); row.removeFromLeft (6);
        const int bw = (row.getWidth() - 8) / 3;
        saveButton.setBounds (row.removeFromLeft (bw)); row.removeFromLeft (4);
        openButton.setBounds (row.removeFromLeft (bw)); row.removeFromLeft (4);
        deleteButton.setBounds (row);
    }
    stripeArea = { 0, 118, W, 12 };

    auto r = getLocalBounds().withTrimmedTop (130).reduced (12, 0).withTrimmedBottom (12);
    const int gap = 8, bandH = 24;
    bandAreas[0] = r.removeFromTop (bandH);
    auto top = r.removeFromTop (330);
    oracleArea = top.removeFromRight (470);
    top.removeFromRight (gap);
    depthsArea = top;
    deltaButton->setBounds (depthsArea.getRight() - 160, bandAreas[0].getY() + 2, 160, 22);
    if (mixStrip != nullptr)   // MIX BUS, over THE ORACLE (HEAR REMOVED has the end of THE DEEP's part of the band)
    {
        const int x0 = juce::jmax (depthsArea.getRight() + 12, bandAreas[0].getRight() - 470);
        mixStrip->setBounds (x0, bandAreas[0].getY() + 3, bandAreas[0].getRight() - 4 - x0, bandAreas[0].getHeight() - 3);
    }
    depths.setBounds (depthsArea.reduced (8));
    oracle.setBounds (oracleArea);

    r.removeFromTop (4);
    bandAreas[1] = r.removeFromTop (bandH);
    auto row = r;
    const std::vector<float> weights { 2.25f, 1.9f, 1.75f, 1.8f, 2.35f, 1.45f, 2.75f };
    float total = 0; for (auto w : weights) total += w;
    const int avail = row.getWidth() - gap * (int) (weights.size() - 1);
    for (size_t i = 0; i < plates.size(); ++i)
    {
        const int w = i + 1 == plates.size() ? row.getWidth() : (int) ((float) avail * weights[i] / total);
        layoutPlate (plates[i], row.removeFromLeft (w));
        row.removeFromLeft (gap);
    }
    buildBackground();
}

void MakaraEditor::buildBackground()
{
    const float scale = 2.0f;
    const int W = getWidth(), H = getHeight();
    if (W <= 0 || H <= 0) return;
    juce::Image base (juce::Image::RGB, W, H, false);

    struct PlateInfo { juce::Rectangle<float> r; juce::String title; };
    std::vector<PlateInfo> pls;
    pls.push_back ({ depthsArea.toFloat(), {} });
    pls.push_back ({ oracleArea.toFloat(), {} });
    for (auto& p : plates) pls.push_back ({ p.bounds.toFloat(), p.title });
    pls.push_back ({ badgeArea.toFloat(), {} });
    const auto stripe = stripeArea.toFloat();
    const auto well = eyeWell.toFloat();

    {
        juce::Image::BitmapData bd (base, juce::Image::BitmapData::writeOnly);
        for (int py = 0; py < H; ++py)
        {
            const float y = (float) py;
            for (int px = 0; px < W; ++px)
            {
                const float x = (float) px;
                tex::RGB col;
                int inside = -1; float edge = 1e9f; bool shadow = false;
                for (int i = 0; i < (int) pls.size(); ++i)
                {
                    const auto& pr = pls[(size_t) i].r;
                    if (pr.contains (x, y)) { inside = i; edge = std::min ({ x - pr.getX(), pr.getRight() - x, y - pr.getY(), pr.getBottom() - y }); break; }
                    if (pr.translated (3.0f, 4.0f).contains (x, y)) shadow = true;
                }
                if (well.translated (3.0f, 4.0f).contains (x, y) && ! well.contains (x, y)) shadow = true;

                if (stripe.contains (x, y))
                {
                    const bool red = std::fmod (x + y + 1000.0f, 28.0f) < 14.0f;
                    const float wear = tex::fbm (x / 12.0f, y / 4.0f, 2024, 3);
                    col = red ? tex::rgb (juce::Colour (0xff8a1810)) : tex::rgb (juce::Colour (0xff141010));
                    col = tex::mix (col, tex::rustAt (x, y, 0.3f, 99), tex::smoothstep (0.5f, 0.68f, wear));
                    col = tex::mul (col, 0.85f + 0.15f * tex::hash (px, py, 3));
                }
                else if (well.contains (x, y))
                {
                    // the porthole: black water with a red glow from below
                    const float cx = (x - well.getCentreX()) / (well.getWidth() * 0.5f), cy = (y - well.getCentreY()) / (well.getHeight() * 0.5f);
                    const float haze = juce::jlimit (0.0f, 1.0f, 1.0f - std::sqrt (cx * cx * 0.7f + cy * cy));
                    const float murk = tex::fbm (x / 22.0f, y / 30.0f, 616, 4);
                    col = tex::mix (tex::rgb (juce::Colour (0xff030404)), tex::rgb (juce::Colour (0xff240807)), haze * (0.35f + 0.65f * murk));
                }
                else if (inside >= 0)
                {
                    const float d = tex::fbm (x / 30.0f, y / 30.0f, 211, 3);
                    tex::RGB steel = tex::mix (tex::rgb (juce::Colour (0xff1e1a17)), tex::rgb (juce::Colour (0xff332c27)), d);
                    const float u = std::fmod (x + y + 2000.0f, 16.0f) / 16.0f, v = std::fmod (x - y + 2000.0f, 16.0f) / 16.0f;
                    const float tread = (std::abs (u - 0.5f) < 0.08f && std::abs (v - 0.25f) < 0.18f) || (std::abs (v - 0.5f) < 0.08f && std::abs (u - 0.75f) < 0.18f) ? 1.0f : 0.0f;
                    steel = tex::mix (steel, tex::rgb (juce::Colour (0xff4a4038)), tread * 0.55f);
                    const float edgeRust = (1.0f - juce::jlimit (0.0f, 1.0f, edge / 14.0f)) * tex::smoothstep (0.35f, 0.6f, tex::vnoise (x / 6.0f, y / 6.0f, 17));
                    const float bloom = tex::smoothstep (0.6f, 0.75f, tex::fbm (x / 55.0f, y / 55.0f, 404, 3)) * 0.7f;
                    col = tex::mix (steel, tex::rustAt (x, y, 0.15f, 1337), juce::jlimit (0.0f, 1.0f, edgeRust + bloom));
                    col = tex::mul (col, 0.88f);
                }
                else
                {
                    col = tex::rustAt (x, y, 0.1f, 42);
                    if (shadow) col = tex::mul (col, 0.45f);
                }
                if (! well.contains (x, y))
                {
                    const float streak = tex::fbm (x / 9.0f, y / 240.0f, 909, 3);
                    const float drip = tex::smoothstep (0.58f, 0.78f, streak) * (0.25f + 0.5f * y / (float) H);
                    col = tex::mul (col, 1.0f - drip * 0.6f);
                    const float runoff = tex::smoothstep (0.66f, 0.82f, tex::fbm (x / 5.0f, y / 120.0f, 31337, 2));
                    col = tex::mix (col, tex::rgb (pal::rustDeep), runoff * 0.35f);
                    const float oil = tex::smoothstep (0.7f, 0.8f, tex::fbm (x / 70.0f, y / 50.0f, 555, 3));
                    col = tex::mul (col, 1.0f - oil * 0.45f);
                    if (tex::hash (px, py, 5) > 0.988f) col = tex::mul (col, 0.45f);
                }
                const float grime = 0.72f + 0.28f * tex::fbm (x / 260.0f, y / 260.0f, 77, 2);
                const float dx = (x / (float) W - 0.5f) * 2.0f, dy = (y / (float) H - 0.5f) * 2.0f;
                const float vig = 1.0f - 0.45f * std::min (1.0f, (dx * dx + dy * dy) * 0.6f);
                col = tex::mul (col, grime * vig);
                bd.setPixelColour (px, py, juce::Colour::fromFloatRGBA (juce::jlimit (0.0f, 1.0f, col.r), juce::jlimit (0.0f, 1.0f, col.g),
                                                                        juce::jlimit (0.0f, 1.0f, col.b), 1.0f));
            }
        }
    }

    const int PW = (int) ((float) W * scale), PH = (int) ((float) H * scale);
    background = juce::Image (juce::Image::RGB, PW, PH, false);
    juce::Graphics g (background);
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImage (base, 0, 0, PW, PH, 0, 0, W, H);
    g.addTransform (juce::AffineTransform::scale (scale));
    juce::Random rnd (1991);

    auto rivet = [&] (float cx, float cy, float rad)
    {
        g.setColour (juce::Colours::black.withAlpha (0.6f)); g.fillEllipse (cx - rad + 1, cy - rad + 1.5f, rad * 2, rad * 2);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff8a7a68), cx - rad * 0.4f, cy - rad * 0.5f, juce::Colour (0xff2a201a), cx + rad, cy + rad, true));
        g.fillEllipse (cx - rad, cy - rad, rad * 2, rad * 2);
        g.setColour (pal::rust.withAlpha (0.55f)); g.drawEllipse (cx - rad, cy - rad, rad * 2, rad * 2, 1.2f);
        g.setColour (pal::rustDeep.withAlpha (0.35f)); g.fillRect (cx - 0.8f, cy + rad, 1.6f, 3.0f + rnd.nextFloat() * 9.0f);
    };
    auto plateFrame = [&] (juce::Rectangle<float> pr)
    {
        g.setColour (juce::Colours::white.withAlpha (0.07f)); g.drawLine (pr.getX() + 2, pr.getY() + 1, pr.getRight() - 2, pr.getY() + 1, 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.55f)); g.drawRect (pr, 1.0f);
        rivet (pr.getX() + 6, pr.getY() + 6, 3.0f); rivet (pr.getRight() - 6, pr.getY() + 6, 3.0f);
        rivet (pr.getX() + 6, pr.getBottom() - 6, 3.0f); rivet (pr.getRight() - 6, pr.getBottom() - 6, 3.0f);
    };

    for (int i = 0; i < 420; ++i)
    {
        const float x = rnd.nextFloat() * (float) W, y = rnd.nextFloat() * (float) H;
        if (well.contains (x, y) || depthsArea.toFloat().reduced (6).contains (x, y)) continue;
        const float len = 6.0f + rnd.nextFloat() * 70.0f, ang = rnd.nextFloat() * juce::MathConstants<float>::pi;
        g.setColour ((rnd.nextBool() ? juce::Colour (0xffd0c0a8) : juce::Colours::black).withAlpha (0.04f + rnd.nextFloat() * 0.1f));
        g.drawLine (x, y, x + std::cos (ang) * len, y + std::sin (ang) * len, 0.5f + rnd.nextFloat() * 0.6f);
    }

    int seed = 10;
    for (auto& pl : pls)
    {
        plateFrame (pl.r);
        if (pl.title.isEmpty()) continue;
        auto title = tex::distressedText (pl.title, (int) pl.r.getWidth() - 40, 18, tex::stencil (14.0f), pal::paint,
                                          juce::Justification::centredLeft, scale, 0.2f, seed++, 0.08f);
        g.setOpacity (1.0f);
        g.drawImage (title, juce::Rectangle<float> (pl.r.getX() + 14, pl.r.getY() + 7, pl.r.getWidth() - 40, 18.0f));
    }
    // recessed wells: the depths screen and the meters
    for (auto rr : { depthsArea.reduced (8), meterArea })
        if (! rr.isEmpty()) { g.setColour (juce::Colours::black.withAlpha (0.6f)); g.fillRoundedRectangle (rr.toFloat().expanded (4.0f), 4.0f); }

    // the porthole: heavy riveted iron ring
    {
        g.setColour (juce::Colours::black.withAlpha (0.8f)); g.drawRect (well, 3.0f);
        g.setColour (juce::Colour (0xff3a2a20)); g.drawRect (well.expanded (3.0f), 3.0f);
        g.setColour (pal::rust.withAlpha (0.5f)); g.drawRect (well.expanded (4.5f), 1.0f);
        for (int ix = 0; ix < 3; ++ix)
            for (int iy = 0; iy < 2; ++iy)
                rivet (well.getX() + (float) ix * 0.5f * well.getWidth() + (float) (ix - 1) * 1.5f,
                       well.getY() + (float) iy * well.getHeight() + (iy == 0 ? -1.5f : 1.5f), 3.2f);
    }

    // section bands
    {
        const char* names[2] = { "THE DEEP", "THE CHAIN" };
        const char* blurbs[2] = { "IN, OUT, AND WHAT DRUMS CUTS  //  THE ORACLE JUDGES THE RAW DRUMS",
                                  "CLEANUP  >  RING  >  TRANSIENT  >  HARSHNESS  >  SCULPT  >  GLUE  >  POLISH  //  ON THE DRUM BUS OR ANY DRUM TRACK" };
        for (int i = 0; i < 2; ++i)
        {
            const auto band = bandAreas[(size_t) i].toFloat();
            if (band.isEmpty()) continue;
            const float ty = band.getY() + 4.0f, th = band.getHeight() - 4.0f;
            juce::GlyphArrangement ga; ga.addLineOfText (tex::stencil (19.0f).withExtraKerningFactor (0.22f), names[i], 0, 0);
            const float nw = ga.getBoundingBox (0, -1, true).getWidth() + 8.0f;
            auto lbl = tex::distressedText (names[i], (int) nw + 8, (int) th, tex::stencil (19.0f), pal::signalHot, juce::Justification::centredLeft, scale, 0.2f, 31 + i, 0.22f);
            auto sub = tex::distressedText (blurbs[i], 720, (int) th, tex::plainBold (10.0f), pal::paintDim, juce::Justification::centredLeft, scale, 0.15f, 61 + i, 0.18f);
            g.setColour (juce::Colours::black);
            g.setOpacity (0.7f); g.drawImage (lbl, juce::Rectangle<float> (band.getX() + 3.5f, ty + 1.5f, nw + 8.0f, th));
            g.setOpacity (1.0f); g.drawImage (lbl, juce::Rectangle<float> (band.getX() + 2.0f, ty, nw + 8.0f, th));
            const float sx = band.getX() + nw + 14.0f;
            g.drawImage (sub, juce::Rectangle<float> (sx, ty + 1.0f, 720.0f, th));
            juce::GlyphArrangement gs; gs.addLineOfText (tex::plainBold (10.0f).withExtraKerningFactor (0.18f), blurbs[i], 0, 0);
            const float rx = sx + gs.getBoundingBox (0, -1, true).getWidth() + 16.0f, ry = ty + th * 0.5f + 1.0f;
            const float re = i == 0 && deltaButton != nullptr ? (float) deltaButton->getX() - 12.0f : band.getRight();   // HEAR REMOVED sits at the end of THE DEEP's band
            if (rx < re - 20.0f)
            {
                g.setColour (juce::Colours::black.withAlpha (0.7f)); g.drawLine (rx, ry, re, ry, 2.0f);
                g.setColour (pal::rust.withAlpha (0.7f));            g.drawLine (rx, ry + 1.5f, re, ry + 1.5f, 1.0f);
                rivet (re - 4.0f, ry, 2.6f);
            }
        }
    }

    g.setColour (juce::Colours::black.withAlpha (0.75f));
    g.drawLine (0, stripe.getY(), (float) W, stripe.getY(), 1.5f);
    g.drawLine (0, stripe.getBottom(), (float) W, stripe.getBottom(), 1.5f);

    // CASTLE DANGER MUSIC COMPANY badge with the castle crest
    const auto badge = badgeArea.toFloat();
    g.setColour (pal::paint.withAlpha (0.22f)); g.drawRect (badge.reduced (5.0f), 1.0f);
    drawCastleCrest (g, crestArea.toFloat());
    const float tx = (float) crestArea.getRight() + 8.0f, tw = badge.getRight() - tx - 10.0f;
    auto l1 = tex::distressedText ("CASTLE DANGER", (int) tw, 28, tex::stencil (25.0f), juce::Colour (0xffeadfc4), juce::Justification::centredLeft, scale, 0.24f, 4242, 0.08f);
    auto l2 = tex::distressedText ("MUSIC COMPANY", (int) tw, 20, tex::stencil (17.0f), pal::rustLight, juce::Justification::centredLeft, scale, 0.24f, 4343, 0.2f);
    auto l3 = tex::distressedText ("WE MAKE MUSIC", (int) tw, 14, tex::plainBold (9.0f), pal::paintDim, juce::Justification::centredLeft, scale, 0.15f, 4444, 0.3f);
    g.setColour (juce::Colours::black);
    g.setOpacity (0.7f); g.drawImage (l1, juce::Rectangle<float> (tx + 1.5f, badge.getY() + 13.0f, tw, 28.0f));
    g.setOpacity (1.0f); g.drawImage (l1, juce::Rectangle<float> (tx, badge.getY() + 11.0f, tw, 28.0f));
    g.setOpacity (0.7f); g.drawImage (l2, juce::Rectangle<float> (tx + 1.5f, badge.getY() + 40.0f, tw, 20.0f));
    g.setOpacity (1.0f); g.drawImage (l2, juce::Rectangle<float> (tx, badge.getY() + 38.0f, tw, 20.0f));
    g.drawImage (l3, juce::Rectangle<float> (tx + 1.0f, badge.getY() + 60.0f, tw, 14.0f));

    auto sub = tex::distressedText ("DRUM POLISH FROM THE DEEP  //  V" + juce::String (JucePlugin_VersionString),
                                    330, 14, tex::plainBold (10.5f), pal::paintDim, juce::Justification::centredLeft, scale, 0.15f, 99, 0.16f);
    g.setOpacity (1.0f);
    g.drawImage (sub, juce::Rectangle<float> ((float) logoArea.getX() + 4, 90.0f, 330.0f, 14.0f));
    auto plab = tex::distressedText ("PRESET", 120, 16, tex::stencil (14.0f), pal::paint, juce::Justification::centredLeft, scale, 0.2f, 7, 0.15f);
    g.drawImage (plab, juce::Rectangle<float> ((float) presetArea.getX() + 2, (float) presetArea.getY(), 120.0f, 16.0f));
    auto slab = tex::distressedText ("SOURCE", 120, 16, tex::stencil (14.0f), pal::paint, juce::Justification::centredLeft, scale, 0.2f, 8, 0.15f);
    g.drawImage (slab, juce::Rectangle<float> ((float) sourceArea.getX() + 2, (float) sourceArea.getY(), 120.0f, 16.0f));
    auto shint = tex::distressedText ("WHAT DRUMS IS ON", 170, 14, tex::plainBold (9.0f), pal::paintDim, juce::Justification::centredLeft, scale, 0.15f, 9, 0.2f);
    g.drawImage (shint, juce::Rectangle<float> ((float) sourceArea.getX() + 2, 74.0f, 170.0f, 14.0f));

    // the logo: MAKARA in rusty blood red, dripping
    {
        const int lw = logoArea.getWidth(), lh = logoArea.getHeight() + 14;
        logoImage = juce::Image (juce::Image::ARGB, (int) ((float) lw * scale), (int) ((float) lh * scale), true);
        juce::Graphics lg (logoImage);
        lg.addTransform (juce::AffineTransform::scale (scale));
        auto f = tex::stencil (66.0f).withExtraKerningFactor (0.12f);
        {
            juce::GlyphArrangement all; all.addLineOfText (f, "DRUMS", 0, 0);
            const float wAll = all.getBoundingBox (0, -1, true).getWidth();
            if (wAll > (float) lw - 8.0f) f = f.withHeight (66.0f * ((float) lw - 8.0f) / wAll);
        }
        const float textH = 64.0f;
        lg.setGradientFill (juce::ColourGradient (pal::signalHot, 0, 8.0f, juce::Colour (0xff7a1008), 0, textH, false));
        lg.setFont (f);
        lg.drawText ("DRUMS", 2, 0, lw - 4, (int) textH, juce::Justification::centredLeft, false);
        juce::GlyphArrangement ga; ga.addLineOfText (f, "DRUMS", 2.0f, 0.0f);
        const auto wb = ga.getBoundingBox (0, -1, true);
        float dripTop = textH * 0.8f;
        {
            juce::Image::BitmapData bd (logoImage, juce::Image::BitmapData::readOnly);
            for (int y = bd.height - 1; y >= 0; --y)
            {
                int solid = 0;
                for (int x = 0; x < bd.width; x += 2) if (bd.getPixelColour (x, y).getAlpha() > 160) ++solid;
                if (solid > 6) { dripTop = (float) y / scale; break; }
            }
        }
        const float x0 = 2.0f, x1 = 2.0f + std::min ((float) lw - 6.0f, wb.getWidth());
        tex::distress (logoImage, scale, 0.3f, 666);
        juce::Graphics dg (logoImage);
        dg.addTransform (juce::AffineTransform::scale (scale));
        juce::Random drip (23);
        for (int i = 0; i < 10; ++i)
        {
            const float x = x0 + 8 + drip.nextFloat() * (x1 - x0 - 16);
            const float len = 5.0f + drip.nextFloat() * 14.0f, wdt = 2.0f + drip.nextFloat() * 2.2f;
            dg.setColour (juce::Colour (0xffa0160c));
            dg.fillRoundedRectangle (x - wdt * 0.5f, dripTop - 5, wdt, len, wdt * 0.5f);
            dg.fillEllipse (x - wdt * 0.8f, dripTop - 5 + len - wdt, wdt * 1.6f, wdt * 1.9f);
        }
    }
}

void MakaraEditor::paint (juce::Graphics& g)
{
    if (background.isValid()) g.drawImage (background, getLocalBounds().toFloat());
    else g.fillAll (pal::ironDark);
    if (logoImage.isValid())
    {
        const float alpha = juce::jlimit (0.45f, 1.0f, 1.0f - flicker * 0.6f);
        const auto la = logoArea.toFloat().withHeight ((float) logoArea.getHeight() + 14.0f);
        g.setColour (juce::Colours::black);
        g.setOpacity (0.65f); g.drawImage (logoImage, la.translated (2.5f, 3.5f));
        g.setOpacity (alpha); g.drawImage (logoImage, la);
        g.setOpacity (1.0f);
    }
    // plates glow while their stage is on
    for (auto& pl : plates)
    {
        if (pl.switches.empty() || ! pl.on()) continue;
        auto rb = pl.bounds.toFloat();
        for (int i = 1; i <= 5; ++i)
        {
            g.setColour (pal::signalHot.withAlpha (0.12f * (1.0f - (float) i / 6.0f)));
            g.drawRect (rb.expanded ((float) i * 1.5f), 1.5f);
        }
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff8a1408).withAlpha (0.14f), rb.getX(), rb.getY(), juce::Colours::transparentBlack, rb.getX(), rb.getY() + rb.getHeight() * 0.6f, false));
        g.fillRect (rb);
        g.setColour (pal::signalHot.withAlpha (0.85f)); g.drawRect (rb.reduced (1.0f), 1.5f);
        g.setColour (pal::signalHot); g.setFont (tex::stencil (14.0f).withExtraKerningFactor (0.08f));
        g.drawText (pl.title, juce::Rectangle<float> (rb.getX() + 14, rb.getY() + 7, rb.getWidth() - 40, 18.0f), juce::Justification::centredLeft);
    }
    if (deltaButton != nullptr && deltaButton->getToggleState())
    {
        auto rb = depthsArea.toFloat();
        g.setColour (pal::hazard.withAlpha (0.8f)); g.drawRect (rb.reduced (2.0f), 2.0f);
    }
}

void MakaraEditor::paintOverChildren (juce::Graphics& g)
{
    // gain-reduction bars under the plate titles
    for (auto& pl : plates)
    {
        if (pl.grBar.isEmpty() || pl.gr == nullptr) continue;
        auto bar = pl.grBar.toFloat();
        const float gr = juce::jlimit (0.0f, 12.0f, pl.gr->load());
        g.setColour (juce::Colour (0xff0c0a08)); g.fillRect (bar);
        g.setColour (pal::signalHot.withAlpha (pl.on() ? 0.95f : 0.3f));
        g.fillRect (bar.withWidth (bar.getWidth() * gr / 12.0f));
        g.setColour (juce::Colours::black.withAlpha (0.8f)); g.drawRect (bar, 1.0f);
    }
    if (deltaButton != nullptr && deltaButton->getToggleState())
    {
        g.setColour (pal::hazard); g.setFont (tex::stencil (13.0f).withExtraKerningFactor (0.1f));
        g.drawText ("HEAR REMOVED: YOU HEAR ONLY WHAT DRUMS TAKES OUT", depthsArea.reduced (16, 14).removeFromTop (16), juce::Justification::centredRight);
    }
    if (meterArea.isEmpty()) return;
    auto m = meterArea.toFloat().reduced (2.0f, 4.0f);
    const float bw = (m.getWidth() - 6) * 0.5f;
    auto drawBar = [&] (juce::Rectangle<float> bar, float lvl, const char* lbl)
    {
        auto lab = bar.removeFromBottom (14);
        g.setColour (juce::Colour (0xff0c0a08)); g.fillRect (bar);
        const float db = juce::Decibels::gainToDecibels (lvl, -60.0f);
        const float frac = juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f);
        const int segs = 16;
        const float sh = (bar.getHeight() - 4.0f) / (float) segs;
        for (int i = 0; i < segs; ++i)
        {
            const float t = (float) (i + 1) / (float) segs;
            const auto cell = juce::Rectangle<float> (bar.getX() + 3, bar.getBottom() - 2 - (float) (i + 1) * sh, bar.getWidth() - 6, sh - 1.5f);
            const bool lit = t <= frac + 1e-4f;
            const auto c = t > 0.94f ? pal::signalHot : (t > 0.8f ? pal::hazard : pal::paint.darker (0.15f));
            g.setColour (lit ? c : c.withAlpha (0.08f)); g.fillRect (cell);
        }
        g.setColour (pal::paintDim); g.setFont (tex::stencil (12.0f).withExtraKerningFactor (0.1f));
        g.drawText (lbl, lab.expanded (8, 0), juce::Justification::centred, false);
    };
    drawBar (m.removeFromLeft (bw), inMeter, "IN");
    m.removeFromLeft (6);
    drawBar (m.removeFromLeft (bw), outMeter, "OUT");
}

void MakaraEditor::timerCallback()
{
    const float in = proc.engine.inLevel.exchange (0.0f), out = proc.engine.outLevel.exchange (0.0f);
    inMeter = std::max (in, inMeter * 0.85f);
    outMeter = std::max (out, outMeter * 0.85f);
    eye.update (inMeter, 1.0f / 30.0f);
    auto& rnd = juce::Random::getSystemRandom();
    flicker = (rnd.nextFloat() < 0.03f + outMeter * 0.2f) ? rnd.nextFloat() : flicker * 0.5f;
    repaint (logoArea.expanded (4).withHeight (logoArea.getHeight() + 22));
    depths.refresh();
    if (++tick % 6 == 0) { oracle.refresh(); mixStrip->refresh(); }
    if (proc.presetVersion.load() != lastPresetVersion) refreshPresetBox();
    bool platesChanged = false;
    for (auto& pl : plates) if (pl.on() != pl.wasOn) { pl.wasOn = pl.on(); platesChanged = true; }
    if (deltaButton->getToggleState() != lastDelta) { lastDelta = deltaButton->getToggleState(); platesChanged = true; }
    if (platesChanged) repaint();
    else
    {
        for (auto& pl : plates) if (! pl.grBar.isEmpty()) repaint (pl.grBar.expanded (2));
        if (! meterArea.isEmpty()) repaint (meterArea);
    }
}

//==============================================================================
// PRESETS
void MakaraEditor::refreshPresetBox()
{
    lastPresetVersion = proc.presetVersion.load();
    userFiles = MakaraProcessor::getUserPresets();
    const auto current = proc.getCurrentPresetName();

    presetBox.clear (juce::dontSendNotification);
    presetBox.addSectionHeading ("Factory Presets");
    for (int i = 0; i < proc.getNumPrograms(); ++i) presetBox.addItem (proc.getProgramName (i), i + 1);
    presetBox.addSeparator();
    presetBox.addSectionHeading ("User Presets");
    if (userFiles.isEmpty()) { presetBox.addItem ("(none saved yet)", 999); presetBox.setItemEnabled (999, false); }
    for (int i = 0; i < userFiles.size(); ++i) presetBox.addItem (userFiles[i].getFileNameWithoutExtension(), kUserIdBase + i);

    int selected = 0;
    for (int i = 0; i < userFiles.size() && selected == 0; ++i)
        if (userFiles[i] == MakaraProcessor::fileForPresetName (current)) selected = kUserIdBase + i;
    for (int i = 0; i < proc.getNumPrograms() && selected == 0; ++i)
        if (proc.getProgramName (i) == current) selected = i + 1;
    if (selected != 0) presetBox.setSelectedId (selected, juce::dontSendNotification);
    else presetBox.setText (current, juce::dontSendNotification);
    deleteButton.setEnabled (selected >= kUserIdBase);
}

void MakaraEditor::openPresetFolder()
{
    auto folder = MakaraProcessor::getUserPresetFolder();
    if (! folder.createDirectory() || ! folder.startAsProcess()) // opens the folder itself in Finder / Explorer
        showMessage ("Couldn't open the presets folder", "Your user presets live in:\n" + folder.getFullPathName());
    refreshPresetBox(); // pick up files added by hand while the plugin was open
}

void PresetMenu::showPopup()
{
    // same as ComboBox::showPopup, except the result is always reported, even when it's the item already selected
    auto* root = getRootMenu();
    if (root == nullptr || root->getNumItems() == 0) { juce::ComboBox::showPopup(); return; }
    juce::PopupMenu menu (*root);
    const int selected = getSelectedId();
    for (juce::PopupMenu::MenuItemIterator it (menu, true); it.next();)
        if (auto& item = it.getItem(); item.itemID != 0) item.isTicked = item.itemID == selected;
    menu.setLookAndFeel (&getLookAndFeel());
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                            .withItemThatMustBeVisible (selected).withInitiallySelectedItem (selected)
                            .withMinimumWidth (getWidth()).withMaximumNumColumns (1).withStandardItemHeight (getHeight()),
                        [safe = juce::Component::SafePointer<PresetMenu> (this)] (int result)
                        {
                            if (safe == nullptr || result == 0) return;
                            if (result == safe->getSelectedId()) { if (safe->onPick) safe->onPick (result); }
                            else safe->setSelectedId (result, juce::sendNotificationSync);
                        });
}

void MakaraEditor::stepPreset (int delta)
{
    std::vector<int> ids;
    for (int i = 0; i < proc.getNumPrograms(); ++i) ids.push_back (i + 1);
    for (int i = 0; i < userFiles.size(); ++i) ids.push_back (kUserIdBase + i);
    auto it = std::find (ids.begin(), ids.end(), presetBox.getSelectedId());
    const int pos = it == ids.end() ? 0 : (int) (it - ids.begin());
    const int n = (int) ids.size();
    presetBox.setSelectedId (ids[(size_t) (((pos + delta) % n + n) % n)], juce::sendNotificationSync);
}

void MakaraEditor::showDialog (const juce::String& title, const juce::String& message, bool withTextField, const juce::String& initialText,
                                  juce::StringArray buttons, std::function<void (int, const juce::String&)> onResult)
{
    juce::Component::SafePointer<MakaraEditor> safe (this);
    dialog = std::make_unique<PresetDialog> (title, message, withTextField, initialText, buttons,
        [safe, onResult] (int index, const juce::String& text)
        {
            // close first, then act (the result may open another dialog)
            juce::MessageManager::callAsync ([safe, onResult, index, text]
            {
                if (safe == nullptr) return;
                safe->dialog.reset();
                if (onResult) onResult (index, text);
            });
        });
    addAndMakeVisible (*dialog);
    dialog->setBounds (getLocalBounds());
}

void MakaraEditor::showMessage (const juce::String& title, const juce::String& text)
{
    showDialog (title, text, false, {}, { "OK" }, {});
}

void MakaraEditor::promptSave()
{
    const bool onUser = presetBox.getSelectedId() >= kUserIdBase;
    juce::Component::SafePointer<MakaraEditor> safe (this);
    auto doSave = [safe] (const juce::String& name)
    {
        if (safe == nullptr) return;
        if (! safe->proc.saveUserPreset (name))
            safe->showMessage ("Couldn't save preset", "Drums couldn't write the preset file to:\n"
                                                         + MakaraProcessor::getUserPresetFolder().getFullPathName());
        else safe->refreshPresetBox();
    };

    showDialog ("SAVE PRESET", "Name your preset:", true, onUser ? proc.getCurrentPresetName() : juce::String(), { "Save", "Cancel" },
        [safe, doSave] (int button, const juce::String& text)
        {
            if (button != 0 || safe == nullptr) return;
            const auto name = text.trim();
            if (name.isEmpty()) { safe->showMessage ("SAVE PRESET", "Please enter a name for the preset."); return; }
            for (int i = 0; i < safe->proc.getNumPrograms(); ++i)
                if (safe->proc.getProgramName (i).equalsIgnoreCase (name))
                {
                    safe->showMessage ("SAVE PRESET", "\"" + name + "\" is a factory preset name. Please choose another name.");
                    return;
                }
            if (MakaraProcessor::fileForPresetName (name).existsAsFile())
            {
                safe->showDialog ("REPLACE PRESET?", "A preset named \"" + name + "\" already exists. Replace it with the current settings?",
                                  false, {}, { "Replace", "Cancel" },
                                  [doSave, name] (int b, const juce::String&) { if (b == 0) doSave (name); });
                return;
            }
            doSave (name);
        });
}

void MakaraEditor::confirmDelete()
{
    const int id = presetBox.getSelectedId();
    if (id < kUserIdBase || id - kUserIdBase >= userFiles.size()) return;
    const auto file = userFiles[id - kUserIdBase];
    juce::Component::SafePointer<MakaraEditor> safe (this);
    showDialog ("DELETE PRESET?", "Delete \"" + file.getFileNameWithoutExtension() + "\"? This can't be undone.", false, {},
                { "Delete", "Cancel" }, [safe, file] (int b, const juce::String&)
                {
                    if (b != 0 || safe == nullptr) return;
                    file.deleteFile();
                    safe->refreshPresetBox();
                });
}

//==============================================================================
PresetDialog::PresetDialog (const juce::String& t, const juce::String& m, bool withTextField, const juce::String& initialText,
                            juce::StringArray names, std::function<void (int, const juce::String&)> cb)
    : title (t), message (m), hasField (withTextField), onClose (std::move (cb))
{
    setWantsKeyboardFocus (true);
    if (hasField)
    {
        field.setText (initialText, false);
        field.setInputRestrictions (60);
        field.setSelectAllWhenFocused (true);
        field.setFont (font (15.0f));
        field.setIndents (8, 6);
        field.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0f0b09));
        field.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff5a3420));
        field.setColour (juce::TextEditor::focusedOutlineColourId, pal::rustLight);
        field.setColour (juce::TextEditor::textColourId, pal::paint);
        field.setColour (juce::TextEditor::highlightColourId, pal::rust.withAlpha (0.6f));
        field.setColour (juce::CaretComponent::caretColourId, pal::signalHot);
        field.onReturnKey = [this] { finish (0); };
        field.onEscapeKey = [this] { finish ((int) buttons.size() - 1); };
        addAndMakeVisible (field);
    }
    for (int i = 0; i < names.size(); ++i)
    {
        auto* b = buttons.add (new juce::TextButton (names[i]));
        b->onClick = [this, i] { finish (i); };
        addAndMakeVisible (b);
    }
}

void PresetDialog::parentHierarchyChanged()
{
    if (isShowing())
        juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<PresetDialog> (this)]
        {
            if (sp == nullptr) return;
            if (sp->hasField) sp->field.grabKeyboardFocus(); else sp->grabKeyboardFocus();
        });
}

void PresetDialog::finish (int index)
{
    if (onClose == nullptr) return;
    auto cb = std::move (onClose);
    onClose = nullptr;
    cb (index, field.getText());
}

bool PresetDialog::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::returnKey) { finish (0); return true; }
    if (k == juce::KeyPress::escapeKey) { finish ((int) buttons.size() - 1); return true; }
    return true; // keep keys from leaking to the host while the dialog is open
}

void PresetDialog::resized()
{
    panel = getLocalBounds().withSizeKeepingCentre (380, hasField ? 190 : 160);
    auto r = panel.reduced (20);
    r.removeFromTop (30); // title
    r.removeFromTop (hasField ? 22 : 50); // message
    if (hasField) { field.setBounds (r.removeFromTop (32)); r.removeFromTop (16); }
    auto row = r.removeFromBottom (28);
    for (int i = (int) buttons.size() - 1; i >= 0; --i) { buttons[i]->setBounds (row.removeFromRight (96)); row.removeFromRight (8); }
}

void PresetDialog::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.72f));
    auto p = panel.toFloat();
    g.setColour (juce::Colour (0xff1a1411)); g.fillRect (p);
    g.setGradientFill (juce::ColourGradient (pal::rustDeep.withAlpha (0.5f), p.getX(), p.getY(), juce::Colours::transparentBlack, p.getX(), p.getY() + p.getHeight() * 0.6f, false));
    g.fillRect (p);
    g.setColour (pal::rust); g.drawRect (p, 2.0f);
    g.setColour (juce::Colours::black.withAlpha (0.6f)); g.drawRect (p.reduced (2.0f), 1.0f);
    for (auto pt : { juce::Point<float> (p.getX() + 8, p.getY() + 8), { p.getRight() - 8, p.getY() + 8 }, { p.getX() + 8, p.getBottom() - 8 }, { p.getRight() - 8, p.getBottom() - 8 } })
    {
        g.setColour (juce::Colour (0xff6a5a4c)); g.fillEllipse (pt.x - 3, pt.y - 3, 6, 6);
        g.setColour (pal::rust.withAlpha (0.6f)); g.drawEllipse (pt.x - 3, pt.y - 3, 6, 6, 1.0f);
    }
    auto r = panel.reduced (22);
    g.setColour (pal::signalHot); g.setFont (tex::stencil (19.0f).withExtraKerningFactor (0.1f));
    g.drawText (title, r.removeFromTop (30), juce::Justification::centredLeft);
    g.setColour (pal::paint); g.setFont (tex::plainBold (13.0f));
    g.drawFittedText (message, r.removeFromTop (hasField ? 22 : 50), juce::Justification::topLeft, 3);
}

//==============================================================================
void PowerButton::paintButton (juce::Graphics& g, bool hi, bool)
{
    // indicator lamp + stencilled label on a rusty plate (Dominatrix / Cutthroat style)
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    const bool on = getToggleState();
    const auto lit = pal::signalHot;
    g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRoundedRectangle (r.translated (1.0f, 1.5f), 3.0f);
    g.setGradientFill (juce::ColourGradient (on ? juce::Colour (0xff4a1a10) : juce::Colour (0xff2a221d), 0, r.getY(),
                                             juce::Colour (0xff120d0b), 0, r.getBottom(), false));
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (on ? lit.withAlpha (0.85f) : (hi ? pal::rustLight : juce::Colour (0xff5a3420))); g.drawRoundedRectangle (r, 3.0f, 1.2f);
    const float d = r.getHeight() * 0.42f;
    auto led = juce::Rectangle<float> (d, d).withCentre ({ r.getX() + r.getHeight() * 0.55f, r.getCentreY() });
    if (on)
    {
        juce::Path lp; lp.addEllipse (led);
        juce::DropShadow (lit.withAlpha (0.9f), 10, {}).drawForPath (g, lp);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xfffff0c0), led.getCentreX(), led.getCentreY(), lit, led.getX(), led.getY(), true));
    }
    else g.setColour (juce::Colour (0xff2a1c16));
    g.fillEllipse (led);
    g.setColour (juce::Colours::black.withAlpha (0.7f)); g.drawEllipse (led, 1.0f);
    g.setColour (on ? pal::paint : pal::paintDim);
    g.setFont (tex::stencil (13.5f).withExtraKerningFactor (0.1f));
    g.drawFittedText (getButtonText(), r.withTrimmedLeft (r.getHeight() * 0.9f).withTrimmedRight (4).toNearestInt(), juce::Justification::centred, 1, 0.7f);
}

