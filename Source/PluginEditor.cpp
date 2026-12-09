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
LeviathanLookAndFeel::LeviathanLookAndFeel()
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

juce::Font LeviathanLookAndFeel::getComboBoxFont (juce::ComboBox&) { return tex::plainBold (13.0f); }
juce::Font LeviathanLookAndFeel::getTextButtonFont (juce::TextButton&, int h) { return tex::stencil (juce::jmin (15.0f, (float) h * 0.62f)).withExtraKerningFactor (0.08f); }

void LeviathanLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool hi, bool down)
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

void LeviathanLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (juce::Colour (0xff0f0b09)); g.fillRoundedRectangle (r, 3.0f);
    g.setColour (box.isMouseOver (true) ? pal::rustLight : juce::Colour (0xff6a3a20)); g.drawRoundedRectangle (r, 3.0f, 1.2f);
    juce::Path arrow; const float ax = (float) w - 16.0f, ay = (float) h * 0.5f;
    arrow.addTriangle (ax - 5, ay - 3, ax + 5, ay - 3, ax, ay + 4);
    g.setColour (pal::signal); g.fillPath (arrow);
}

void LeviathanLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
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
// LEVIATHAN BEACON
void SerpentView::update (float level, float dt)
{
    time += dt;
    glow += ((0.25f + std::min (1.0f, level * 3.0f) * 0.75f) - glow) * 0.15f;
    ringTimer -= dt;
    if (ringTimer <= 0 && level > 0.015f)
        for (auto& r : rings) if (r < 0) { r = 0; ringTimer = 0.5f - 0.28f * std::min (1.0f, level * 3.0f); break; }
    for (auto& r : rings) if (r >= 0) { r += dt * 0.5f; if (r > 1.0f) r = -1.0f; }
    repaint();
}

void SerpentView::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    const float W = b.getWidth(), H = b.getHeight();
    const float sea = b.getY() + H * 0.74f;
    const float bob = std::sin (time * 1.1f) * H * 0.025f;
    const juce::Point<float> eye (b.getX() + W * 0.215f, b.getY() + H * 0.30f + bob);
    const float thick = H * 0.15f;
    const juce::Colour hide (0xff3b2a1f), hideDark (0xff140c08), scale (0xff8a4a22);

    // sonar rings from the eye, one per note
    for (auto r : rings)
    {
        if (r < 0) continue;
        const float rad = H * 0.12f + r * W * 0.55f;
        const float al = (1.0f - r) * (1.0f - r) * (0.25f + 0.6f * glow);
        juce::Path arc;
        arc.addCentredArc (eye.x, eye.y, rad, rad * 0.8f, 0.0f, 0.35f, juce::MathConstants<float>::pi - 0.35f + 1.2f, true);
        g.setColour (pal::signalHot.withAlpha (al * 0.45f)); g.strokePath (arc, juce::PathStrokeType (3.5f));
        g.setColour (pal::paint.withAlpha (al * 0.4f));      g.strokePath (arc, juce::PathStrokeType (1.0f));
    }

    auto strokeBody = [&] (const juce::Path& spine, float w)
    {
        juce::Path body; juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (body, spine);
        juce::DropShadow (juce::Colours::black.withAlpha (0.8f), 8, { 2, 3 }).drawForPath (g, body);
        const auto bb = body.getBounds();
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff6a4630), bb.getX(), bb.getY(), hideDark, bb.getX(), bb.getBottom(), false));
        g.fillPath (body);
        // scales: little rusty arcs along the spine
        const float len = spine.getLength();
        for (float d = 4.0f; d < len - 4.0f; d += w * 0.45f)
        {
            const auto p = spine.getPointAlongPath (d);
            juce::Path sc; sc.addCentredArc (p.x, p.y - w * 0.12f, w * 0.22f, w * 0.18f, 0.0f, -1.2f, 1.2f, true);
            g.setColour (scale.withAlpha (0.55f)); g.strokePath (sc, juce::PathStrokeType (1.0f));
        }
        g.setColour (hideDark); g.strokePath (body, juce::PathStrokeType (1.2f));
        g.setColour (pal::rustLight.withAlpha (0.25f)); g.strokePath (spine, juce::PathStrokeType (1.0f), juce::AffineTransform::translation (0, -w * 0.32f));
    };
    auto spikes = [&] (const juce::Path& spine, float w, float from, float to)
    {
        const float len = spine.getLength();
        for (float d = len * from; d < len * to; d += w * 0.7f)
        {
            const auto p = spine.getPointAlongPath (d), q = spine.getPointAlongPath (std::min (len, d + 2.0f));
            const float ang = std::atan2 (q.y - p.y, q.x - p.x) - juce::MathConstants<float>::halfPi;
            const auto tip = p + juce::Point<float> (std::cos (ang), std::sin (ang)) * (w * 0.95f);
            const auto l = p + juce::Point<float> (std::cos (ang + 1.3f), std::sin (ang + 1.3f)) * (w * 0.3f);
            const auto r = p + juce::Point<float> (std::cos (ang - 1.3f), std::sin (ang - 1.3f)) * (w * 0.3f);
            juce::Path s; s.addTriangle (l, tip, r);
            g.setColour (juce::Colour (0xff2a1a12)); g.fillPath (s);
            g.setColour (pal::rust.withAlpha (0.6f)); g.strokePath (s, juce::PathStrokeType (0.8f));
        }
    };

    // the coils rising out of the sea behind the neck
    for (int i = 0; i < 3; ++i)
    {
        const float cx = b.getX() + W * (0.47f + 0.18f * (float) i), hw = W * (0.075f - 0.008f * (float) i);
        const float hh = H * (0.34f - 0.06f * (float) i) + std::sin (time * 1.3f + (float) i * 1.7f) * H * 0.03f;
        juce::Path spine;
        spine.startNewSubPath (cx - hw, sea + thick);
        spine.cubicTo (cx - hw, sea - hh, cx + hw, sea - hh, cx + hw, sea + thick);
        const float w = thick * (1.0f - 0.15f * (float) i);
        strokeBody (spine, w);
        spikes (spine, w, 0.3f, 0.7f);
    }

    // the neck and head
    {
        juce::Path neck;
        neck.startNewSubPath (b.getX() + W * 0.36f, sea + thick);
        neck.cubicTo (b.getX() + W * 0.36f, sea - H * 0.25f, b.getX() + W * 0.25f, eye.y + H * 0.28f, eye.x + W * 0.03f, eye.y + H * 0.06f);
        strokeBody (neck, thick * 1.1f);
        spikes (neck, thick * 1.1f, 0.25f, 0.85f);

        juce::Path head;   // a long, wedge-shaped skull pointing left, jaw slightly open
        const float hx = eye.x, hy = eye.y;
        head.startNewSubPath (hx + W * 0.05f, hy - H * 0.07f);
        head.quadraticTo (hx - W * 0.02f, hy - H * 0.11f, hx - W * 0.1f, hy - H * 0.01f);
        head.lineTo (hx - W * 0.115f, hy + H * 0.02f);
        head.lineTo (hx - W * 0.04f, hy + H * 0.035f);
        head.lineTo (hx - W * 0.095f, hy + H * 0.08f);
        head.quadraticTo (hx - W * 0.01f, hy + H * 0.11f, hx + W * 0.05f, hy + H * 0.08f);
        head.closeSubPath();
        juce::DropShadow (juce::Colours::black.withAlpha (0.8f), 8, { 2, 3 }).drawForPath (g, head);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff7a5236), hx, hy - H * 0.1f, hideDark, hx, hy + H * 0.12f, false));
        g.fillPath (head);
        g.setColour (hideDark); g.strokePath (head, juce::PathStrokeType (1.2f));
        // horns swept back
        for (int k = 0; k < 2; ++k)
        {
            juce::Path horn;
            const float ox = hx + W * (0.01f + 0.025f * (float) k), oy = hy - H * (0.075f - 0.01f * (float) k);
            horn.startNewSubPath (ox - 2.0f, oy);
            horn.quadraticTo (ox + W * 0.04f, oy - H * 0.12f, ox + W * 0.08f, oy - H * 0.1f);
            horn.quadraticTo (ox + W * 0.035f, oy - H * 0.06f, ox + 3.0f, oy + 1.0f);
            horn.closeSubPath();
            g.setColour (juce::Colour (0xff9a8a78).withAlpha (0.85f - 0.25f * (float) k)); g.fillPath (horn);
            g.setColour (hideDark); g.strokePath (horn, juce::PathStrokeType (0.8f));
        }
        // teeth in the open jaw
        g.setColour (pal::paint.withAlpha (0.8f));
        for (int k = 0; k < 4; ++k)
        {
            const float tx = hx - W * (0.1f - 0.016f * (float) k), ty = hy + H * (0.02f + 0.004f * (float) k);
            juce::Path t; t.addTriangle (tx, ty, tx + 2.5f, ty, tx + 1.2f, ty + H * 0.035f);
            g.fillPath (t);
        }
        // the eye burns with the bass
        const float er = H * 0.028f;
        juce::Path e; e.addEllipse (eye.x - er * 1.4f, eye.y - er, er * 2.8f, er * 2.0f);
        juce::DropShadow (pal::signalHot.withAlpha (0.5f + 0.5f * glow), (int) (H * 0.2f * (0.5f + glow)), {}).drawForPath (g, e);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffffd08a), eye.x, eye.y, pal::signal, eye.x + er * 1.4f, eye.y, true));
        g.fillPath (e);
        g.setColour (juce::Colours::black); g.fillRect (juce::Rectangle<float> (eye.x - 0.8f, eye.y - er * 0.9f, 1.6f, er * 1.8f));
    }

    // the black sea, waves rolling
    {
        juce::Path water;
        water.startNewSubPath (b.getX(), b.getBottom());
        for (float x = 0; x <= W; x += 3.0f)
            water.lineTo (b.getX() + x, sea + std::sin (x * 0.09f + time * 2.2f) * 2.2f + std::sin (x * 0.031f - time * 1.3f) * 2.8f);
        water.lineTo (b.getRight(), b.getBottom()); water.closeSubPath();
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff10161a), 0, sea, juce::Colour (0xff020304), 0, b.getBottom(), false));
        g.fillPath (water);
        juce::Path crest;
        for (float x = 0; x <= W; x += 3.0f)
        {
            const float y = sea + std::sin (x * 0.09f + time * 2.2f) * 2.2f + std::sin (x * 0.031f - time * 1.3f) * 2.8f;
            if (x == 0) crest.startNewSubPath (b.getX() + x, y); else crest.lineTo (b.getX() + x, y);
        }
        g.setColour (pal::paint.withAlpha (0.35f)); g.strokePath (crest, juce::PathStrokeType (1.0f));
        g.setColour (pal::signalHot.withAlpha (0.12f * glow)); g.strokePath (crest, juce::PathStrokeType (3.0f));
    }
}

//==============================================================================
// THE DEPTHS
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
    for (int i = 0; i < leviathan::Engine::kDisplayPoints; ++i)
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

    // markers: SUB CUT shade, the SPLIT point, the STRINGS zone and the KICK duck (flash while they work)
    auto& ap = proc.apvts;
    if (ap.getRawParameterValue ("subOn")->load() > 0.5f)
    {
        const float x = xForHz (ap.getRawParameterValue ("subCut")->load());
        g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRect (juce::Rectangle<float> (plot.getX(), plot.getY(), x - plot.getX(), plot.getHeight()));
        g.setColour (pal::rust.withAlpha (0.7f)); g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
    }
    if (ap.getRawParameterValue ("splitOn")->load() > 0.5f)
    {
        const float x = xForHz (ap.getRawParameterValue ("splitHz")->load());
        g.setColour (pal::paintDim.withAlpha (0.5f));
        for (float y = plot.getY(); y < plot.getBottom(); y += 8.0f) g.drawVerticalLine ((int) x, y, std::min (plot.getBottom(), y + 4.0f));
        g.setFont (tex::stencil (11.0f));
        g.drawText ("SPLIT", juce::Rectangle<float> (x + 3, plot.getBottom() - 34, 60, 12), juce::Justification::centredLeft);
    }
    if (ap.getRawParameterValue ("kickOn")->load() > 0.5f)
    {
        const float gr = proc.engine.grKick.load();
        if (gr > 0.5f)
        {
            const float x1 = xForHz (140.0f);
            g.setColour (pal::signalHot.withAlpha (juce::jlimit (0.0f, 0.3f, gr * 0.025f))); g.fillRect (juce::Rectangle<float> (plot.getX(), plot.getY(), x1 - plot.getX(), plot.getHeight()));
            g.setColour (pal::signalHot); g.setFont (tex::stencil (11.0f));
            g.drawText ("KICK", juce::Rectangle<float> (plot.getX(), plot.getY() + 16, x1 - plot.getX(), 12), juce::Justification::centred);
        }
    }
    if (ap.getRawParameterValue ("noiseOn")->load() > 0.5f)
    {
        const float gr = proc.engine.grNoise.load();
        const float x0 = xForHz (2000.0f), x1 = plot.getRight();
        g.setColour (pal::hazard.withAlpha (0.04f + juce::jlimit (0.0f, 0.25f, gr * 0.03f))); g.fillRect (juce::Rectangle<float> (x0, plot.getY(), x1 - x0, plot.getHeight()));
        g.setColour (pal::hazard.withAlpha (0.7f)); g.setFont (tex::stencil (11.0f));
        g.drawText ("STRINGS", juce::Rectangle<float> (x0, plot.getBottom() - 34, x1 - x0, 12), juce::Justification::centred);
    }

    // spectra
    const int n = leviathan::Engine::kDisplayPoints;
    auto curve = [&] (const std::array<float, leviathan::Engine::kDisplayPoints>& v, bool closed)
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

    // what RESONANCE is cutting: blood red, hanging from the top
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
    g.setColour (pal::signalHot); g.drawText ("RESONANCE CUT", lg, juce::Justification::centredLeft);
}

//==============================================================================
// THE ORACLE
OraclePanel::OraclePanel (LeviathanProcessor& p) : proc (p)
{
    listenButton.setTooltip ("START OVER: the Oracle forgets what it heard and judges the next take from scratch");
    listenButton.onClick = [this] { proc.cancelLearn(); proc.resetOracle(); justLearned = false; refresh(); };
    learnButton.setTooltip ("AUTO-SET: click, then play about 8 seconds of the bass part. Leviathan sets SUB CUT, NOISE, RESONANCE, LEVELER, "
                            "MONO LOWS and SCULPT to suit the bass. Your levels are left alone. Click again to cancel");
    learnButton.onClick = [this]
    {
        if (proc.isLearning()) proc.cancelLearn(); else { proc.startLearn(); justLearned = false; }
        refresh();
    };
    learnButton.getProperties().set ("red", true);
    addAndMakeVisible (listenButton); addAndMakeVisible (learnButton);
    reading = leviathan::readOracle (proc.engine.oracle);
}

void OraclePanel::resized()
{
    auto r = getLocalBounds().reduced (12, 8);
    r.removeFromTop (26);   // title
    statusArea = r.removeFromTop (16);
    r.removeFromTop (6);
    lampArea = r.removeFromTop (54);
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
    reading = leviathan::readOracle (proc.engine.oracle);
    if (proc.pollLearn()) { justLearned = true; learnFlash = 1.0f; }
    learnFlash *= 0.9f;
    learnButton.setButtonText (proc.isLearning() ? "PLAYING... " + juce::String (juce::roundToInt (proc.learnProgress() * 100)) + "%"
                                                 : (justLearned && learnFlash > 0.05f) ? "AUTO-SET DONE" : "AUTO-SET");
    repaint();
}

void OraclePanel::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    // title
    g.setColour (pal::signalHot); g.setFont (tex::stencil (18.0f).withExtraKerningFactor (0.14f));
    g.drawText ("THE ORACLE", b.reduced (14, 6).removeFromTop (26), juce::Justification::centredLeft);
    g.setColour (pal::paintDim); g.setFont (tex::plainBold (9.5f));
    g.drawText ("ADVICE FOR YOUR BASS TONE", b.reduced (14, 6).removeFromTop (26), juce::Justification::centredRight);

    // status line
    juce::String status;
    if (proc.isLearning()) status = "AUTO-SET: play the bass... " + juce::String (reading.seconds, 1) + " / " + juce::String ((int) LeviathanProcessor::kLearnSeconds) + " s heard";
    else if (! reading.enough) status = reading.seconds < 0.05f ? "Listening. Play the bass part (a verse or a riff)." : "Listening... " + juce::String (reading.seconds, 1) + " s of playing heard";
    else status = "Heard " + juce::String (juce::roundToInt (reading.seconds)) + " s of playing" + (justLearned ? "  //  AUTO-SET DONE: the chain is set" : "");
    g.setColour (justLearned ? pal::hazard : pal::paint.withAlpha (0.85f)); g.setFont (tex::plainBold (11.0f));
    g.drawText (status, statusArea.toFloat(), juce::Justification::centredLeft);

    // lamps, 2 rows of 4
    const int cols = 4;
    for (size_t i = 0; i < reading.checks.size(); ++i)
    {
        const auto& ck = reading.checks[i];
        const int row = (int) i / cols, col = (int) i % cols;
        const float cw = (float) lampArea.getWidth() / cols, ch = (float) lampArea.getHeight() / 2.0f;
        auto cell = juce::Rectangle<float> ((float) lampArea.getX() + (float) col * cw, (float) lampArea.getY() + (float) row * ch, cw, ch).reduced (2.0f);
        g.setColour (juce::Colour (0xff0c0a08)); g.fillRoundedRectangle (cell, 3.0f);
        g.setColour (juce::Colour (0xff3a2418)); g.drawRoundedRectangle (cell, 3.0f, 1.0f);
        const auto col0 = ck.lamp == leviathan::Lamp::Warn ? pal::signalHot : ck.lamp == leviathan::Lamp::Caution ? pal::hazard
                        : ck.lamp == leviathan::Lamp::Ok ? juce::Colour (0xff8fa06a) : juce::Colour (0xff3a2c24);
        auto led = juce::Rectangle<float> (10, 10).withCentre ({ cell.getX() + 11, cell.getCentreY() });
        if (ck.lamp != leviathan::Lamp::Unknown)
        {
            juce::Path lp; lp.addEllipse (led);
            juce::DropShadow (col0.withAlpha (0.8f), 8, {}).drawForPath (g, lp);
        }
        g.setColour (col0); g.fillEllipse (led);
        g.setColour (juce::Colours::black.withAlpha (0.6f)); g.drawEllipse (led, 1.0f);
        g.setColour (ck.lamp == leviathan::Lamp::Unknown ? pal::paintDim.withAlpha (0.6f) : pal::paint);
        g.setFont (tex::stencil (12.5f).withExtraKerningFactor (0.08f));
        g.drawText (ck.name, cell.withTrimmedLeft (20), juce::Justification::centredLeft);
    }

    // low end gauge
    {
        auto gr = gainArea.toFloat();
        auto lbl = gr.removeFromLeft (100);
        g.setColour (pal::paintDim); g.setFont (tex::stencil (11.5f).withExtraKerningFactor (0.08f));
        g.drawText ("LOW END", lbl, juce::Justification::centredLeft);
        auto bar = gr.reduced (0, 6);
        g.setColour (juce::Colour (0xff0c0a08)); g.fillRect (bar);
        const float w = bar.getWidth();
        g.setColour (pal::signal.withAlpha (0.3f));                   g.fillRect (bar.withWidth (w * 0.2f));
        g.setColour (pal::hazard.withAlpha (0.25f));                  g.fillRect (bar.withX (bar.getX() + w * 0.2f).withWidth (w * 0.12f));
        g.setColour (juce::Colour (0xff8fa06a).withAlpha (0.18f));    g.fillRect (bar.withX (bar.getX() + w * 0.32f).withWidth (w * 0.36f));
        g.setColour (pal::hazard.withAlpha (0.25f));                  g.fillRect (bar.withX (bar.getX() + w * 0.68f).withWidth (w * 0.12f));
        g.setColour (pal::signal.withAlpha (0.3f));                   g.fillRect (bar.withTrimmedLeft (w * 0.8f));
        if (reading.enough)
        {
            const float x = bar.getX() + w * juce::jlimit (0.0f, 10.0f, reading.weight) / 10.0f;
            g.setColour (pal::paint); g.fillRect (juce::Rectangle<float> (x - 1.5f, bar.getY() - 3, 3, bar.getHeight() + 6));
        }
        g.setColour (juce::Colours::black.withAlpha (0.8f)); g.drawRect (bar, 1.0f);
        g.setColour (pal::paintDim.withAlpha (0.7f)); g.setFont (tex::plainBold (8.5f));
        g.drawText ("THIN", bar.withTrimmedLeft (3), juce::Justification::centredLeft);
        g.drawText ("HEAVY", bar.withTrimmedRight (3), juce::Justification::centredRight);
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
                const bool want = pass == 0 ? ck.lamp == leviathan::Lamp::Warn : ck.lamp == leviathan::Lamp::Caution;
                if (! want || ck.heard.empty()) continue;
                const auto col = pass == 0 ? pal::signalHot : pal::hazard;
                g.setColour (col); g.setFont (tex::plainBold (11.5f));
                g.drawFittedText (juce::String (ck.name) + ": " + ck.heard, t.removeFromTop (16).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
                g.setColour (pal::paint.withAlpha (0.85f)); g.setFont (tex::plainBold (10.5f));
                g.drawFittedText ("Try: " + juce::String (ck.fix), t.removeFromTop (28).toNearestInt(), juce::Justification::topLeft, 2, 0.85f);
                t.removeFromTop (3);
                ++shown;
            }
        if (shown == 0)
        {
            g.setColour (pal::paint.withAlpha (0.8f)); g.setFont (tex::plainBold (11.5f));
            juce::String msg;
            if (! reading.enough) msg = "Put Leviathan first on the bass track (after any amp sim) and play the part. The Oracle listens to the raw bass and tells you what to fix at the amp, the DI or the instrument, before you polish it here.";
            else
            {
                msg = "The bass sounds solid and ready for the mix. Nothing to fix at the source.";
                for (auto& ck : reading.checks) if (ck.lamp == leviathan::Lamp::Unknown && ! ck.heard.empty()) { msg += "\n" + juce::String (ck.heard); break; }
            }
            g.drawFittedText (msg, t.toNearestInt(), juce::Justification::topLeft, 6);
        }
    }
    if (learnFlash > 0.02f) { g.setColour (pal::hazard.withAlpha (0.35f * learnFlash)); g.drawRect (b, 3.0f); }
}

//==============================================================================
// EDITOR
LeviathanEditor::LeviathanEditor (LeviathanProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (beacon); beacon.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (voice);
    addAndMakeVisible (oracle);

    auto plate = [&] (const juce::String& title, std::vector<Knob*> ks, std::vector<PowerButton*> sws, std::atomic<float>* gr = nullptr, PowerButton* cell = nullptr)
    {
        Plate pl; pl.title = title; pl.knobs = std::move (ks); pl.switches = std::move (sws); pl.gr = gr; pl.cellButton = cell;
        plates.push_back (std::move (pl));
    };
    plate ("CLEANUP", { makeKnob ("subCut", "Sub Cut"), makeKnob ("noise", "Noise") },
           { makeSwitch ("subOn", "SUB", "Sub cut on / off"), makeSwitch ("noiseOn", "NOISE", "String and fret noise tamer on / off") }, &proc.engine.grNoise);
    monoButton = makeSwitch ("monoLows", "MONO LOWS", "MONO LOWS: folds everything under the split to mono, so a stereo bass stays solid on club systems and vinyl");
    plate ("SPLIT", { makeKnob ("splitHz", "Freq"), makeKnob ("grit", "Grit"), makeKnob ("squash", "Squash") },
           { makeSwitch ("splitOn", "ON", "Split on / off") }, &proc.engine.grSquash, monoButton);
    plate ("RESONANCE", { makeKnob ("depth", "Depth"), makeKnob ("boom", "Boom"), makeKnob ("sharp", "Sharp") },
           { makeSwitch ("resOn", "ON", "Resonance suppressor on / off") }, &proc.engine.grRes);
    plate ("LEVELER", { makeKnob ("squeeze", "Squeeze"), makeKnob ("punch", "Punch") },
           { makeSwitch ("levelOn", "ON", "Leveler on / off") }, &proc.engine.grLevel);
    plate ("SCULPT", { makeKnob ("sub", "Sub"), makeKnob ("thump", "Thump"), makeKnob ("growl", "Growl"), makeKnob ("clank", "Clank") },
           { makeSwitch ("sculptOn", "ON", "Sculpt EQ on / off") });
    plate ("KICK SPACE", { makeKnob ("duck", "Duck"), makeKnob ("duckLen", "Length") },
           { makeSwitch ("kickOn", "ON", "Kick space on / off") }, &proc.engine.grKick);
    plate ("POLISH", { makeKnob ("harmonics", "Harmonics"), makeKnob ("heat", "Heat") }, { makeSwitch ("polishOn", "ON", "Polish on / off") });
    plate ("IN / OUT", { makeKnob ("inputDb", "Input"), makeKnob ("mix", "Mix"), makeKnob ("outputDb", "Output") }, {});
    kickPlate = &plates[5];
    deltaButton = makeSwitch ("delta", "HEAR REMOVED", "HEAR REMOVED: play only what SUB CUT, NOISE and RESONANCE take out. You should hear rumble, squeaks and boom, not the notes");

    presetBox.onPick = [this] (int id)
    {
        if (id >= kUserIdBase && id - kUserIdBase < userFiles.size())
        {
            if (! proc.loadUserPreset (userFiles[id - kUserIdBase]))
                showMessage ("Couldn't load preset", "That preset file is missing or damaged.");
        }
        else if (id >= 1 && id <= proc.getNumPrograms())
            proc.setCurrentProgram (id - 1);
    };
    presetBox.onChange = [this] { presetBox.onPick (presetBox.getSelectedId()); };
    addAndMakeVisible (presetBox);
    prevButton.onClick = [this] { stepPreset (-1); };
    nextButton.onClick = [this] { stepPreset (1); };
    saveButton.onClick = [this] { promptSave(); };
    deleteButton.onClick = [this] { confirmDelete(); };
    openButton.onClick = [this] { openPresetFolder(); };
   #if JUCE_MAC
    openButton.setTooltip ("Open your user presets folder in Finder, to back up, share or add .leviathan preset files");
   #else
    openButton.setTooltip ("Open your user presets folder in Explorer, to back up, share or add .leviathan preset files");
   #endif
    for (auto* b : { &prevButton, &nextButton, &saveButton, &openButton, &deleteButton }) addAndMakeVisible (*b);
    refreshPresetBox();

    addChildComponent (updateBadge);
    updateBadge.setFont (tex::stencil (13.0f));
    setSize (1680, 720);
    startTimerHz (30);
}

LeviathanEditor::~LeviathanEditor() { setLookAndFeel (nullptr); }

juce::String LeviathanEditor::tipFor (const juce::String& id)
{
    static const std::map<juce::String, juce::String> tips {
        { "subCut", "Sub cut (24 dB/oct): clears rumble and sub-sonic energy below the lowest note, so the speakers spend their power on the notes. 30-40 Hz suits most basses; drop tuned, go lower" },
        { "noise", "Tames string squeaks, fret buzz and finger noise between notes. It leaves the pick and finger attack of each note alone" },
        { "splitHz", "Where the bass splits: below stays clean and solid, above gets GRIT and SQUASH. 100-200 Hz suits most basses" },
        { "grit", "Distortion on the top half only, so the bass growls and cuts through while the lows stay tight" },
        { "squash", "Compression on the top half only: evens out the growl and clank without pumping the lows" },
        { "depth", "How hard RESONANCE ducks ringing peaks (cab, room and body ring) when they flare up. Watch the red curve" },
        { "boom", "Evens out the notes that boom louder than the rest (a room or cab mode). Learns where they are as you play" },
        { "sharp", "Low: catches broad, honky bumps. High: surgical, only narrow ringing peaks" },
        { "squeeze", "Evens out the notes, so every note sits at the same level. The lows are judged clean, not by the clank" },
        { "punch", "Low: grabs the attack too, smooth and round. High: lets the pick or finger attack through before it clamps down" },
        { "sub", "The deep weight under 45 Hz. Careful: most speakers can't play it" },
        { "thump", "Punch and body around 100 Hz, the part you feel" },
        { "growl", "The note itself around 700 Hz: turn up to hear the bass on small speakers" },
        { "clank", "String attack and definition around 2.5 kHz" },
        { "duck", "How far the bass's lows dip when the kick hits. Route the kick drum to Leviathan's sidechain (Kick) input" },
        { "duckLen", "How long the duck lasts after each kick. Shorter for fast double kicks" },
        { "harmonics", "Adds upper harmonics of the low notes, so the bass shows up on phones and laptop speakers" },
        { "heat", "Gentle saturation that only bites on the loud parts" },
        { "inputDb", "Level into Leviathan (the Oracle always hears the bass's own level)" },
        { "mix", "Blend of the polished bass with the untouched one" },
        { "outputDb", "Level out of Leviathan" },
    };
    auto it = tips.find (id);
    return it != tips.end() ? it->second : juce::String();
}

LeviathanEditor::Knob* LeviathanEditor::makeKnob (const juce::String& id, const juce::String& text)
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

PowerButton* LeviathanEditor::makeSwitch (const juce::String& id, const juce::String& text, const juce::String& tip)
{
    auto b = std::make_unique<PowerButton> (text);
    b->setTooltip (tip);
    addAndMakeVisible (*b);
    switchAtts.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, id, *b));
    switches.push_back (std::move (b));
    return switches.back().get();
}

void LeviathanEditor::layoutPlate (Plate& pl, juce::Rectangle<int> area)
{
    pl.bounds = area;
    auto title = area.reduced (10, 5).removeFromTop (24);
    const bool perKnob = pl.switches.size() == pl.knobs.size() && pl.switches.size() > 1;   // CLEANUP: a switch per knob, as its label
    if (! perKnob)
        for (int i = (int) pl.switches.size() - 1; i >= 0; --i)
        {
            pl.switches[(size_t) i]->setBounds (title.removeFromRight (44).reduced (0, 2));
            title.removeFromRight (4);
        }
    pl.grBar = {};
    if (pl.gr != nullptr) pl.grBar = { area.getX() + 14, area.getY() + 30, area.getWidth() - 28, 5 };
    auto inner = area.reduced (10, 6).withTrimmedTop (pl.gr != nullptr ? 34 : 26);
    if (pl.title == "IN / OUT")
    {
        meterArea = inner.removeFromRight (52); inner.removeFromRight (6);
        deltaButton->setBounds (area.getRight() - 128, area.getY() + 7, 118, 22);
    }
    if (perKnob) inner = area.reduced (10, 6).withTrimmedTop (30);
    if (pl.cellButton != nullptr)   // MONO LOWS: a big switch in its own cell after the knobs
    {
        auto cell = inner.removeFromRight (juce::jmax (100, inner.getWidth() / ((int) pl.knobs.size() + 1)));
        pl.cellButton->setBounds (cell.withSizeKeepingCentre (cell.getWidth() - 4, 26).translated (0, -8));
    }
    const int w = inner.getWidth() / (int) pl.knobs.size();
    for (size_t i = 0; i < pl.knobs.size(); ++i)
    {
        auto* k = pl.knobs[i];
        auto cell = inner.removeFromLeft (w);
        auto lab = cell.removeFromTop (perKnob ? 24 : 18);
        if (perKnob) { pl.switches[i]->setBounds (lab.reduced (3, 1)); k->label.setVisible (false); cell.removeFromTop (4); }
        else k->label.setBounds (lab);
        k->slider.setBounds (cell);
    }
}

void LeviathanEditor::resized()
{
    const int W = getWidth();
    beaconWell = { 14, 10, 262, 100 };
    beacon.setBounds (beaconWell.reduced (3, 2));
    logoArea   = { 292, 8, 330, 70 };
    badgeArea  = { 636, 14, 262, 88 };
    crestArea  = { 644, 20, 76, 76 };
    updateBadge.setBounds (crestArea.getRight() + 6, badgeArea.getY() + 57, badgeArea.getRight() - crestArea.getRight() - 14, 18);
    presetArea = { 912, 14, W - 926, 88 };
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
    oracleArea = top.removeFromRight (400);
    top.removeFromRight (gap);
    voiceArea = top;
    voice.setBounds (voiceArea.reduced (8));
    oracle.setBounds (oracleArea);

    r.removeFromTop (4);
    bandAreas[1] = r.removeFromTop (bandH);
    auto row = r;
    const std::vector<float> weights { 2.6f, 4.9f, 3.1f, 2.6f, 4.0f, 2.6f, 2.6f, 3.7f };   // CLEANUP SPLIT RESONANCE LEVELER SCULPT KICK POLISH IN/OUT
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

void LeviathanEditor::buildBackground()
{
    const float scale = 2.0f;
    const int W = getWidth(), H = getHeight();
    if (W <= 0 || H <= 0) return;
    juce::Image base (juce::Image::RGB, W, H, false);

    struct PlateInfo { juce::Rectangle<float> r; juce::String title; };
    std::vector<PlateInfo> pls;
    pls.push_back ({ voiceArea.toFloat(), {} });
    pls.push_back ({ oracleArea.toFloat(), {} });
    for (auto& p : plates) pls.push_back ({ p.bounds.toFloat(), p.title });
    pls.push_back ({ badgeArea.toFloat(), {} });
    const auto stripe = stripeArea.toFloat();
    const auto well = beaconWell.toFloat();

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
                    // the porthole: a black night sky over the sea, with the serpent's red glow
                    const float cx = (x - well.getCentreX()) / (well.getWidth() * 0.5f), cy = (y - well.getCentreY()) / (well.getHeight() * 0.5f);
                    const float haze = juce::jlimit (0.0f, 1.0f, 1.0f - std::sqrt (cx * cx * 0.7f + cy * cy));
                    const float murk = tex::fbm (x / 22.0f, y / 30.0f, 616, 4);
                    col = tex::mix (tex::rgb (juce::Colour (0xff04060a)), tex::rgb (juce::Colour (0xff2a0a08)), haze * (0.35f + 0.65f * murk));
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
        if (well.contains (x, y) || voiceArea.toFloat().reduced (6).contains (x, y)) continue;
        const float len = 6.0f + rnd.nextFloat() * 70.0f, ang = rnd.nextFloat() * juce::MathConstants<float>::pi;
        g.setColour ((rnd.nextBool() ? juce::Colour (0xffd0c0a8) : juce::Colours::black).withAlpha (0.04f + rnd.nextFloat() * 0.1f));
        g.drawLine (x, y, x + std::cos (ang) * len, y + std::sin (ang) * len, 0.5f + rnd.nextFloat() * 0.6f);
    }

    int seed = 10;
    for (auto& pl : pls)
    {
        plateFrame (pl.r);
        if (pl.title.isEmpty()) continue;
        auto title = tex::distressedText (pl.title, (int) pl.r.getWidth() - 40, 18, tex::stencil (15.0f), pal::paint,
                                          juce::Justification::centredLeft, scale, 0.2f, seed++, 0.12f);
        g.setOpacity (1.0f);
        g.drawImage (title, juce::Rectangle<float> (pl.r.getX() + 14, pl.r.getY() + 7, pl.r.getWidth() - 40, 18.0f));
    }
    // recessed wells: the depths screen and the meters
    for (auto rr : { voiceArea.reduced (8), meterArea })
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
        const char* names[2] = { "THE DEPTHS", "THE CHAIN" };
        const char* blurbs[2] = { "WHAT COMES IN, WHAT GOES OUT, AND WHAT LEVIATHAN CUTS  //  THE ORACLE JUDGES THE RAW BASS",
                                  "CLEANUP  >  SPLIT  >  RESONANCE  >  LEVELER  >  SCULPT  >  KICK SPACE  >  POLISH  //  PUT LEVIATHAN FIRST ON THE BASS" };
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
            if (rx < band.getRight() - 20.0f)
            {
                g.setColour (juce::Colours::black.withAlpha (0.7f)); g.drawLine (rx, ry, band.getRight(), ry, 2.0f);
                g.setColour (pal::rust.withAlpha (0.7f));            g.drawLine (rx, ry + 1.5f, band.getRight(), ry + 1.5f, 1.0f);
                rivet (band.getRight() - 4.0f, ry, 2.6f);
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

    auto sub = tex::distressedText ("BASS POLISH FROM THE DEEP  //  V" + juce::String (JucePlugin_VersionString),
                                    330, 14, tex::plainBold (10.5f), pal::paintDim, juce::Justification::centredLeft, scale, 0.15f, 99, 0.16f);
    g.setOpacity (1.0f);
    g.drawImage (sub, juce::Rectangle<float> ((float) logoArea.getX() + 4, 90.0f, 330.0f, 14.0f));
    auto plab = tex::distressedText ("PRESET", 120, 16, tex::stencil (14.0f), pal::paint, juce::Justification::centredLeft, scale, 0.2f, 7, 0.15f);
    g.drawImage (plab, juce::Rectangle<float> ((float) presetArea.getX() + 2, (float) presetArea.getY(), 120.0f, 16.0f));

    // the logo: LEVIATHAN in rusty blood red, dripping
    {
        const int lw = logoArea.getWidth(), lh = logoArea.getHeight() + 14;
        logoImage = juce::Image (juce::Image::ARGB, (int) ((float) lw * scale), (int) ((float) lh * scale), true);
        juce::Graphics lg (logoImage);
        lg.addTransform (juce::AffineTransform::scale (scale));
        auto f = tex::stencil (66.0f).withExtraKerningFactor (0.12f);
        {
            juce::GlyphArrangement all; all.addLineOfText (f, "LEVIATHAN", 0, 0);
            const float wAll = all.getBoundingBox (0, -1, true).getWidth();
            if (wAll > (float) lw - 8.0f) f = f.withHeight (66.0f * ((float) lw - 8.0f) / wAll);
        }
        const float textH = 64.0f;
        lg.setGradientFill (juce::ColourGradient (pal::signalHot, 0, 8.0f, juce::Colour (0xff7a1008), 0, textH, false));
        lg.setFont (f);
        lg.drawText ("LEVIATHAN", 2, 0, lw - 4, (int) textH, juce::Justification::centredLeft, false);
        juce::GlyphArrangement ga; ga.addLineOfText (f, "LEVIATHAN", 2.0f, 0.0f);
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

void LeviathanEditor::paint (juce::Graphics& g)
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
        g.setColour (pal::signalHot); g.setFont (tex::stencil (15.0f).withExtraKerningFactor (0.12f));
        g.drawText (pl.title, juce::Rectangle<float> (rb.getX() + 14, rb.getY() + 7, rb.getWidth() - 40, 18.0f), juce::Justification::centredLeft);
    }
    if (deltaButton != nullptr && deltaButton->getToggleState())
    {
        auto rb = voiceArea.toFloat();
        g.setColour (pal::hazard.withAlpha (0.8f)); g.drawRect (rb.reduced (2.0f), 2.0f);
    }
}

void LeviathanEditor::paintOverChildren (juce::Graphics& g)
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
        g.drawText ("HEAR REMOVED: ONLY WHAT LEVIATHAN TAKES OUT", voiceArea.reduced (16, 14).removeFromTop (16), juce::Justification::centredRight);
    }
    // KICK SPACE tells you when nothing is coming in on the sidechain
    if (kickPlate != nullptr && ! proc.engine.kickHeard.load() && kickPlate->on())
    {
        auto r = kickPlate->grBar.toFloat().expanded (0, 4);
        g.setColour (juce::Colour (0xff0c0a08)); g.fillRect (r);
        g.setColour (pal::hazard.withAlpha (0.85f)); g.setFont (tex::plainBold (9.0f));
        g.drawText ("NO KICK ROUTED", r, juce::Justification::centred);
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

void LeviathanEditor::timerCallback()
{
    const float in = proc.engine.inLevel.exchange (0.0f), out = proc.engine.outLevel.exchange (0.0f);
    inMeter = std::max (in, inMeter * 0.85f);
    outMeter = std::max (out, outMeter * 0.85f);
    beacon.update (inMeter, 1.0f / 30.0f);
    auto& rnd = juce::Random::getSystemRandom();
    flicker = (rnd.nextFloat() < 0.03f + outMeter * 0.2f) ? rnd.nextFloat() : flicker * 0.5f;
    repaint (logoArea.expanded (4).withHeight (logoArea.getHeight() + 22));
    voice.refresh();
    if (++tick % 6 == 0) oracle.refresh();
    if (proc.presetVersion.load() != lastPresetVersion) refreshPresetBox();
    bool platesChanged = false;
    for (auto& pl : plates) if (pl.on() != pl.wasOn) { pl.wasOn = pl.on(); platesChanged = true; }
    if (deltaButton->getToggleState() != lastDelta) { lastDelta = deltaButton->getToggleState(); platesChanged = true; }
    if (monoButton->getToggleState() != lastMono) { lastMono = monoButton->getToggleState(); platesChanged = true; }
    if (proc.engine.kickHeard.load() != lastKickHeard) { lastKickHeard = proc.engine.kickHeard.load(); platesChanged = true; }
    if (platesChanged) repaint();
    else
    {
        for (auto& pl : plates) if (! pl.grBar.isEmpty()) repaint (pl.grBar.expanded (2));
        if (! meterArea.isEmpty()) repaint (meterArea);
    }
}

//==============================================================================
// PRESETS
void LeviathanEditor::refreshPresetBox()
{
    lastPresetVersion = proc.presetVersion.load();
    userFiles = LeviathanProcessor::getUserPresets();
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
        if (userFiles[i] == LeviathanProcessor::fileForPresetName (current)) selected = kUserIdBase + i;
    for (int i = 0; i < proc.getNumPrograms() && selected == 0; ++i)
        if (proc.getProgramName (i) == current) selected = i + 1;
    if (selected != 0) presetBox.setSelectedId (selected, juce::dontSendNotification);
    else presetBox.setText (current, juce::dontSendNotification);
    deleteButton.setEnabled (selected >= kUserIdBase);
}

void LeviathanEditor::openPresetFolder()
{
    auto folder = LeviathanProcessor::getUserPresetFolder();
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

void LeviathanEditor::stepPreset (int delta)
{
    std::vector<int> ids;
    for (int i = 0; i < proc.getNumPrograms(); ++i) ids.push_back (i + 1);
    for (int i = 0; i < userFiles.size(); ++i) ids.push_back (kUserIdBase + i);
    auto it = std::find (ids.begin(), ids.end(), presetBox.getSelectedId());
    const int pos = it == ids.end() ? 0 : (int) (it - ids.begin());
    const int n = (int) ids.size();
    presetBox.setSelectedId (ids[(size_t) (((pos + delta) % n + n) % n)], juce::sendNotificationSync);
}

void LeviathanEditor::showDialog (const juce::String& title, const juce::String& message, bool withTextField, const juce::String& initialText,
                                  juce::StringArray buttons, std::function<void (int, const juce::String&)> onResult)
{
    juce::Component::SafePointer<LeviathanEditor> safe (this);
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

void LeviathanEditor::showMessage (const juce::String& title, const juce::String& text)
{
    showDialog (title, text, false, {}, { "OK" }, {});
}

void LeviathanEditor::promptSave()
{
    const bool onUser = presetBox.getSelectedId() >= kUserIdBase;
    juce::Component::SafePointer<LeviathanEditor> safe (this);
    auto doSave = [safe] (const juce::String& name)
    {
        if (safe == nullptr) return;
        if (! safe->proc.saveUserPreset (name))
            safe->showMessage ("Couldn't save preset", "Leviathan couldn't write the preset file to:\n"
                                                         + LeviathanProcessor::getUserPresetFolder().getFullPathName());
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
            if (LeviathanProcessor::fileForPresetName (name).existsAsFile())
            {
                safe->showDialog ("REPLACE PRESET?", "A preset named \"" + name + "\" already exists. Replace it with the current settings?",
                                  false, {}, { "Replace", "Cancel" },
                                  [doSave, name] (int b, const juce::String&) { if (b == 0) doSave (name); });
                return;
            }
            doSave (name);
        });
}

void LeviathanEditor::confirmDelete()
{
    const int id = presetBox.getSelectedId();
    if (id < kUserIdBase || id - kUserIdBase >= userFiles.size()) return;
    const auto file = userFiles[id - kUserIdBase];
    juce::Component::SafePointer<LeviathanEditor> safe (this);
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

