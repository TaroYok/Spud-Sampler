#include "Neon.h"
#include "ArtData.h"
#include "BinaryData.h"

using namespace juce;

namespace neon
{
// ---------------------------------------------------------------- artwork
static Image load (const char* data, int size) { return ImageCache::getFromMemory (data, size); }

Image panelImage (int theme, int state)
{
    state = jlimit (0, 2, state);
    if (theme == 1)
    {
        if (state == 0) return load (ArtData::panel_pearl_off_jpg, ArtData::panel_pearl_off_jpgSize);
        if (state == 1) return load (ArtData::panel_pearl_rest_jpg, ArtData::panel_pearl_rest_jpgSize);
        return load (ArtData::panel_pearl_peak_jpg, ArtData::panel_pearl_peak_jpgSize);
    }
    if (state == 0) return load (ArtData::panel_topo_off_jpg, ArtData::panel_topo_off_jpgSize);
    if (state == 1) return load (ArtData::panel_topo_rest_jpg, ArtData::panel_topo_rest_jpgSize);
    return load (ArtData::panel_topo_peak_jpg, ArtData::panel_topo_peak_jpgSize);
}

Image overlayImage (bool lit)
{
    return lit ? load (ArtData::overlay_rest_png, ArtData::overlay_rest_pngSize) : load (ArtData::overlay_off_png, ArtData::overlay_off_pngSize);
}

Image knobImage() { return load (ArtData::knob_black_png, ArtData::knob_black_pngSize); }
Image themeThumb (int theme)
{
    return theme == 1 ? load (ArtData::thumb_pearl_jpg, ArtData::thumb_pearl_jpgSize) : load (ArtData::thumb_topo_jpg, ArtData::thumb_topo_jpgSize);
}

PropertiesFile& globalSettings()
{
    static std::unique_ptr<PropertiesFile> f;
    if (f == nullptr)
    {
        PropertiesFile::Options o;
        o.applicationName = "Spud Sampler";
        o.folderName = "Spud Sampler";
        o.filenameSuffix = "settings";
        o.osxLibrarySubFolder = "Application Support";
        f = std::make_unique<PropertiesFile> (o);
    }
    return *f;
}

// ---------------------------------------------------------------- drawing
Faces::Faces()
    : regular (Typeface::createSystemTypefaceFor (BinaryData::InterRegular_ttf, BinaryData::InterRegular_ttfSize)),
      bold (Typeface::createSystemTypefaceFor (BinaryData::InterBold_ttf, BinaryData::InterBold_ttfSize)) {}

Font font (float h, bool bold)
{
    SharedResourcePointer<Faces> f;
    return Font (FontOptions (bold ? f->bold : f->regular).withHeight (h * 1.06f));
}

void drawScreen (Graphics& g, Rectangle<float> r)
{
    g.setGradientFill (ColourGradient (screenTop, 0, r.getY(), screenBot, 0, r.getBottom(), false));
    g.fillRoundedRectangle (r, layout::windowRadius);
}

void drawGlassButton (Graphics& g, Rectangle<float> r, ButtonLook look, Colour accent, bool over, bool down, float rad)
{
    r = r.reduced (0.5f);
    if (look == ButtonLook::on)
    {
        g.setGradientFill (ColourGradient (accent.withAlpha (0.24f), 0, r.getY(), accent.withAlpha (0.08f), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, rad);
        g.setColour (accent.withAlpha (0.26f));                      // soft glow
        g.drawRoundedRectangle (r.expanded (1.5f), rad + 1.5f, 2.0f);
        g.setColour (accent.withAlpha (0.65f));
        g.drawRoundedRectangle (r, rad, 1.0f);
    }
    else
    {
        const float k = look == ButtonLook::open ? 0.14f : (over ? 0.11f : 0.08f);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (k + (down ? 0.04f : 0.0f)), 0, r.getY(), Colours::white.withAlpha (0.02f), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, rad);
        g.setColour (look == ButtonLook::open ? accent.withAlpha (0.7f) : Colour (0xffdccdff).withAlpha (look == ButtonLook::dim ? 0.08f : 0.15f));
        g.drawRoundedRectangle (r, rad, 1.0f);
    }
    // thin bright top edge
    g.setColour (Colours::white.withAlpha (look == ButtonLook::dim ? 0.05f : 0.13f));
    g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + rad * 0.6f, r.getRight() - rad * 0.6f);
}

void drawPopover (Graphics& g, Rectangle<float> r)
{
    r = r.reduced (1.0f);
    for (int i = 6; i >= 1; --i)   // soft shadow
    {
        g.setColour (Colours::black.withAlpha (0.07f));
        g.fillRoundedRectangle (r.translated (0, (float) i * 1.6f).expanded ((float) i), 16.0f + (float) i);
    }
    g.setGradientFill (ColourGradient (Colour (0xfc241e36), 0, r.getY(), Colour (0xfe0e0c16), 0, r.getBottom(), false));
    g.fillRoundedRectangle (r, 16.0f);
    g.setColour (violet.withAlpha (0.10f));
    g.drawRoundedRectangle (r.expanded (1.0f), 17.0f, 2.0f);
    g.setColour (Colour (0xffdccdff).withAlpha (0.14f));
    g.drawRoundedRectangle (r, 16.0f, 1.0f);
    g.setColour (Colours::white.withAlpha (0.16f));
    g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 14, r.getRight() - 14);
}

void drawChevron (Graphics& g, Point<float> c, Colour col)
{
    Path p;
    p.startNewSubPath (c.x - 3.5f, c.y - 1.8f); p.lineTo (c.x, c.y + 1.8f); p.lineTo (c.x + 3.5f, c.y - 1.8f);
    g.setColour (col);
    g.strokePath (p, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
}

void drawKnobFace (Graphics& g, Rectangle<float> box, float pos, bool fromCentre, Colour accent, bool enabled)
{
    // knob artwork: 208 px for a 104 px box whose face is 80 px across (lighting is baked in, so it never turns)
    const float s = box.getWidth() / 104.0f;
    const auto c = box.getCentre();
    const float R = 40.0f * s;
    {
        Graphics::ScopedSaveState ss (g);
        g.setOpacity (enabled ? 1.0f : 0.72f);
        g.drawImage (knobImage(), box, RectanglePlacement::stretchToFit);
    }
    const float start = -MathConstants<float>::pi * 0.75f, end = MathConstants<float>::pi * 0.75f;
    const float ar = R + 5.0f;
    Path track; track.addCentredArc (c.x, c.y, ar, ar, 0, start, end, true);
    g.setColour (Colour (0xffdccdff).withAlpha (0.09f));
    g.strokePath (track, PathStrokeType (2.2f, PathStrokeType::curved, PathStrokeType::rounded));
    const float a = start + (end - start) * jlimit (0.0f, 1.0f, pos);
    if (enabled)
    {
        const float a0 = fromCentre ? 0.0f : start;
        Path arc; arc.addCentredArc (c.x, c.y, ar, ar, 0, jmin (a0, a), jmax (a0, a), true);
        g.setColour (accent.withAlpha (0.22f)); g.strokePath (arc, PathStrokeType (6.0f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (accent);                    g.strokePath (arc, PathStrokeType (2.2f, PathStrokeType::curved, PathStrokeType::rounded));
    }
    // engraved pointer with a neon core
    const Point<float> p0 (c.x + R * 0.40f * std::sin (a), c.y - R * 0.40f * std::cos (a));
    const Point<float> p1 (c.x + R * 0.86f * std::sin (a), c.y - R * 0.86f * std::cos (a));
    g.setColour (Colours::black.withAlpha (0.6f)); g.drawLine ({ p0, p1 }, 3.2f);
    g.setColour (enabled ? accent : Colour (0x8c968cb4)); g.drawLine ({ p0, p1 }, 1.8f);
}

Path icon (Icon i)
{
    Path p;
    switch (i)
    {
        case Icon::prev:   p.startNewSubPath (10, 3.5f); p.lineTo (5.5f, 8); p.lineTo (10, 12.5f); break;
        case Icon::next:   p.startNewSubPath (6, 3.5f); p.lineTo (10.5f, 8); p.lineTo (6, 12.5f); break;
        case Icon::save:   p.startNewSubPath (8, 2.5f); p.lineTo (8, 9.5f); p.startNewSubPath (5, 6.8f); p.lineTo (8, 9.8f); p.lineTo (11, 6.8f);
                           p.startNewSubPath (2.5f, 10.5f); p.lineTo (2.5f, 13.3f); p.lineTo (13.5f, 13.3f); p.lineTo (13.5f, 10.5f); break;
        case Icon::copy:   p.addRoundedRectangle (2.5f, 4.5f, 7.5f, 9.0f, 1.6f); p.startNewSubPath (6, 2.5f); p.lineTo (11.9f, 2.5f);
                           p.quadraticTo (13.5f, 2.5f, 13.5f, 4.1f); p.lineTo (13.5f, 11); break;
        case Icon::undo:   p.startNewSubPath (5.5f, 4); p.lineTo (2.5f, 7); p.lineTo (5.5f, 10); p.startNewSubPath (3, 7); p.lineTo (9.5f, 7);
                           p.addCentredArc (9.5f, 10.5f, 3.5f, 3.5f, 0, 0, MathConstants<float>::pi, false); p.lineTo (7, 14); break;
        case Icon::redo:   p.startNewSubPath (10.5f, 4); p.lineTo (13.5f, 7); p.lineTo (10.5f, 10); p.startNewSubPath (13, 7); p.lineTo (6.5f, 7);
                           p.addCentredArc (6.5f, 10.5f, 3.5f, 3.5f, 0, 0, -MathConstants<float>::pi, false); p.lineTo (9, 14); break;
        case Icon::cog:
        {
            for (int k = 0; k < 8; ++k)
            {
                const float a0 = (float) k * MathConstants<float>::twoPi / 8.0f;
                const float r1 = 6.4f, r2 = 4.9f;
                const float w = 0.28f;
                auto pt = [] (float r, float a) { return Point<float> (8 + r * std::sin (a), 8 - r * std::cos (a)); };
                if (k == 0) p.startNewSubPath (pt (r1, a0 - w)); else p.lineTo (pt (r1, a0 - w));
                p.lineTo (pt (r1, a0 + w));
                p.lineTo (pt (r2, a0 + MathConstants<float>::pi / 8.0f));
                p.lineTo (pt (r1, a0 + MathConstants<float>::twoPi / 8.0f - w));
            }
            p.closeSubPath();
            p.addEllipse (5.7f, 5.7f, 4.6f, 4.6f);
            break;
        }
        case Icon::search: p.addEllipse (2.7f, 2.7f, 8.6f, 8.6f); p.startNewSubPath (10.3f, 10.3f); p.lineTo (13.5f, 13.5f); break;
        case Icon::star:
        {
            for (int k = 0; k < 10; ++k)
            {
                const float a = (float) k * MathConstants<float>::pi / 5.0f;
                const float r = (k % 2 == 0) ? 6.0f : 2.6f;
                const Point<float> pt (8 + r * std::sin (a), 8.6f - r * std::cos (a));
                if (k == 0) p.startNewSubPath (pt); else p.lineTo (pt);
            }
            p.closeSubPath();
            break;
        }
        case Icon::dynamic:   p.startNewSubPath (1.5f, 12); p.quadraticTo (8, 1.5f, 14.5f, 12);
                              p.startNewSubPath (1.5f, 12); p.quadraticTo (8, 7, 14.5f, 12); break;
        case Icon::sidechain: p.startNewSubPath (1.5f, 8); p.lineTo (9.5f, 8); p.startNewSubPath (6.5f, 5); p.lineTo (9.5f, 8); p.lineTo (6.5f, 11);
                              p.startNewSubPath (13, 3); p.lineTo (13, 13); break;
        case Icon::spectral:  for (int k = 0; k < 5; ++k) { const float x = 2.5f + (float) k * 2.75f; const float h = (k % 2 == 0) ? 9.0f : 5.0f;
                                                             p.startNewSubPath (x, 13); p.lineTo (x, 13 - h); } break;
        case Icon::power:     p.addCentredArc (8, 8.8f, 5.2f, 5.2f, 0, 0.75f, MathConstants<float>::twoPi - 0.75f, true);
                              p.startNewSubPath (8, 2); p.lineTo (8, 7.5f); break;
        case Icon::trash:     p.startNewSubPath (2.5f, 4.5f); p.lineTo (13.5f, 4.5f); p.startNewSubPath (6, 4.5f); p.lineTo (6, 3); p.lineTo (10, 3); p.lineTo (10, 4.5f);
                              p.startNewSubPath (4, 4.5f); p.lineTo (4.7f, 13.5f); p.lineTo (11.3f, 13.5f); p.lineTo (12, 4.5f); break;
        case Icon::more:      p.addEllipse (2.2f, 7, 2.2f, 2.2f); p.addEllipse (6.9f, 7, 2.2f, 2.2f); p.addEllipse (11.6f, 7, 2.2f, 2.2f); break;
        case Icon::stereo:    p.addEllipse (1.7f, 3.7f, 8.6f, 8.6f); p.addEllipse (5.7f, 3.7f, 8.6f, 8.6f); break;
        case Icon::check:     p.startNewSubPath (2.5f, 8.4f); p.lineTo (6.2f, 12); p.lineTo (13.5f, 4); break;
        case Icon::autoEq:    p.startNewSubPath (1.5f, 10); p.cubicTo (4, 10, 5, 5, 8, 5); p.cubicTo (11, 5, 12, 11, 14.5f, 11);
                              p.startNewSubPath (12, 2); p.lineTo (12, 5); p.startNewSubPath (10.5f, 3.5f); p.lineTo (13.5f, 3.5f); break;
    }
    return p;
}

void drawIcon (Graphics& g, Icon i, Rectangle<float> r, Colour c, float stroke, bool filled)
{
    auto p = icon (i);
    p.applyTransform (AffineTransform::scale (r.getWidth() / 16.0f, r.getHeight() / 16.0f).translated (r.getX(), r.getY()));
    g.setColour (c);
    if (filled) g.fillPath (p);
    else g.strokePath (p, PathStrokeType (stroke, PathStrokeType::curved, PathStrokeType::rounded));
}

// ---------------------------------------------------------------- look and feel
LookAndFeel::LookAndFeel()
{
    setColour (ResizableWindow::backgroundColourId, page);
    setColour (ComboBox::textColourId, textSoft);
    setColour (ComboBox::arrowColourId, textMid);
    setColour (PopupMenu::backgroundColourId, Colour (0xf0181424).withAlpha (0.0f));   // see-through window: round corners
    setColour (PopupMenu::textColourId, textSoft);
    setColour (PopupMenu::headerTextColourId, textDim);
    setColour (PopupMenu::highlightedBackgroundColourId, violet.withAlpha (0.22f));
    setColour (PopupMenu::highlightedTextColourId, Colours::white);
    setColour (Label::textColourId, textSoft);
    setColour (Slider::textBoxTextColourId, text);
    setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
    setColour (Slider::rotarySliderFillColourId, violet);
    setColour (Slider::trackColourId, violet);
    setColour (TextButton::textColourOffId, textSoft);
    setColour (TextButton::textColourOnId, Colours::white);
    setColour (TextButton::buttonOnColourId, violet);
    setColour (ToggleButton::textColourId, textSoft);
    setColour (ToggleButton::tickColourId, violet);
    setColour (TextEditor::textColourId, text);
    setColour (TextEditor::highlightColourId, violet.withAlpha (0.35f));
    setColour (CaretComponent::caretColourId, core);
    setColour (TextEditor::backgroundColourId, Colours::black.withAlpha (0.25f));
    setColour (TextEditor::outlineColourId, hairline);
    setColour (TextEditor::focusedOutlineColourId, violet.withAlpha (0.6f));
    setColour (TooltipWindow::backgroundColourId, Colour (0xf0181424));
    setColour (TooltipWindow::textColourId, textSoft);
    setColour (AlertWindow::backgroundColourId, Colour (0xff181424));
    setColour (AlertWindow::textColourId, textSoft);
    setColour (AlertWindow::outlineColourId, hairline);
    setColour (ScrollBar::thumbColourId, Colour (0xffdccdff).withAlpha (0.25f));
}

void LookAndFeel::drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down)
{
    const bool on = b.getToggleState();
    drawGlassButton (g, b.getLocalBounds().toFloat(), on ? ButtonLook::on : (b.isEnabled() ? ButtonLook::normal : ButtonLook::dim), violet, over, down);
}

void LookAndFeel::drawButtonText (Graphics& g, TextButton& b, bool, bool)
{
    g.setFont (font (12.0f, true));
    g.setColour (! b.isEnabled() ? textOff : (b.getToggleState() ? Colours::white : textSoft));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (6, 0), Justification::centred, 1);
}

void LookAndFeel::drawToggleButton (Graphics& g, ToggleButton& b, bool, bool)
{   // label on the left, a small switch on the right
    auto r = b.getLocalBounds().toFloat();
    auto sw = r.removeFromRight (34.0f).withSizeKeepingCentre (34.0f, 20.0f);
    const bool on = b.getToggleState();
    g.setColour (b.isEnabled() ? textSoft : textOff);
    g.setFont (font (12.5f));
    g.drawFittedText (b.getButtonText(), r.toNearestInt().withTrimmedRight (6), Justification::centredLeft, 1);
    g.setColour (on ? violet.withAlpha (b.isEnabled() ? 0.75f : 0.3f) : Colours::white.withAlpha (0.08f));
    g.fillRoundedRectangle (sw, 10.0f);
    g.setColour (on ? violet : Colour (0xffdccdff).withAlpha (0.18f));
    g.drawRoundedRectangle (sw, 10.0f, 1.0f);
    auto knob = Rectangle<float> (16, 16).withCentre ({ on ? sw.getRight() - 10.0f : sw.getX() + 10.0f, sw.getCentreY() });
    g.setGradientFill (ColourGradient (Colours::white, 0, knob.getY(), Colour (0xffd9d2ee), 0, knob.getBottom(), false));
    g.fillEllipse (knob);
}

void LookAndFeel::drawComboBox (Graphics& g, int w, int h, bool down, int, int, int, int, ComboBox& box)
{
    drawGlassButton (g, Rectangle<float> ((float) w, (float) h), box.isEnabled() ? (down ? ButtonLook::open : ButtonLook::normal) : ButtonLook::dim, violet,
                     box.isMouseOver (true), false);
    drawChevron (g, { (float) w - 12.0f, (float) h * 0.5f }, box.isEnabled() ? textMid : textOff);
}

void LookAndFeel::positionComboBoxText (ComboBox& box, Label& label)
{
    label.setBounds (6, 1, box.getWidth() - 26, box.getHeight() - 2);
    label.setFont (font (12.5f));
}

void LookAndFeel::drawPopupMenuBackground (Graphics& g, int w, int h)
{   // same smoked glass as the preset browser (the menu window is see-through, so the corners can be round)
    auto r = Rectangle<float> ((float) w, (float) h).reduced (1.0f);
    g.setGradientFill (ColourGradient (Colour (0xfc241e36), 0, r.getY(), Colour (0xfe0e0c16), 0, r.getBottom(), false));
    g.fillRoundedRectangle (r, 12.0f);
    g.setColour (violet.withAlpha (0.12f));
    g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.5f);
    g.setColour (Colour (0xffdccdff).withAlpha (0.14f));
    g.drawRoundedRectangle (r.reduced (1.0f), 11.0f, 1.0f);
    g.setColour (Colours::white.withAlpha (0.16f));
    g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 12, r.getRight() - 12);
}

void LookAndFeel::getIdealPopupMenuItemSize (const String& text, bool sep, int, int& w, int& h)
{
    if (sep) { w = 50; h = 11; return; }
    h = 30;
    w = GlyphArrangement::getStringWidthInt (font (12.5f, true), text) + 72;
}

void LookAndFeel::drawPopupMenuSectionHeader (Graphics& g, const Rectangle<int>& area, const String& name)
{
    g.setColour (textFaint);
    g.setFont (font (11.0f));
    g.drawFittedText (name, area.reduced (14, 0).withTrimmedTop (4), Justification::centredLeft, 1);
}

void LookAndFeel::drawPopupMenuItem (Graphics& g, const Rectangle<int>& area, bool sep, bool active, bool highlighted, bool ticked, bool hasSub,
                                     const String& txt, const String& shortcut, const Drawable* ic, const Colour* textColour)
{
    if (sep)
    {
        g.setColour (Colour (0xffdccdff).withAlpha (0.10f));
        g.fillRect (area.getX() + 8, area.getCentreY(), area.getWidth() - 16, 1);
        return;
    }
    auto r = area.reduced (2, 1).toFloat();
    if (ticked && active)
    {   // the current choice: tinted row with a check, like the preset list
        g.setColour (violet.withAlpha (0.2f)); g.fillRoundedRectangle (r, 8.0f);
        g.setColour (violet.withAlpha (0.35f)); g.drawRoundedRectangle (r, 8.0f, 1.0f);
    }
    else if (highlighted && active) { g.setColour (Colours::white.withAlpha (0.06f)); g.fillRoundedRectangle (r, 8.0f); }
    if (ticked) drawIcon (g, Icon::check, Rectangle<float> (12, 12).withCentre ({ r.getX() + 15.0f, r.getCentreY() }), core, 1.7f);
    auto t = r.withTrimmedLeft (30.0f).withTrimmedRight (10.0f);
    if (ic != nullptr)
    {
        auto ir = t.removeFromLeft (28.0f).withSizeKeepingCentre (26.0f, 15.0f);
        ic->drawWithin (g, ir, RectanglePlacement::centred, active ? 1.0f : 0.4f);
        t.removeFromLeft (8.0f);
    }
    if (hasSub) t.removeFromRight (14.0f);
    g.setColour (! active ? textOff : (textColour != nullptr ? *textColour : (ticked || highlighted ? Colours::white : textSoft)));
    g.setFont (font (12.5f, ticked));
    g.drawFittedText (txt, t.toNearestInt(), Justification::centredLeft, 1);
    if (hasSub)
    {   // sideways chevron
        Path p; const float cx = r.getRight() - 12.0f, cy = r.getCentreY();
        p.startNewSubPath (cx - 1.8f, cy - 3.5f); p.lineTo (cx + 1.8f, cy); p.lineTo (cx - 1.8f, cy + 3.5f);
        g.setColour (textMid); g.strokePath (p, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
    }
    if (shortcut.isNotEmpty())
    {
        g.setColour (textFaint); g.setFont (font (10.5f));
        g.drawText (shortcut, t.toNearestInt(), Justification::centredRight);
    }
}

void LookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider& s)
{
    const float side = (float) jmin (w, h);
    auto box = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).withSizeKeepingCentre (side, side);
    const bool fromCentre = s.getMinimum() < 0 && s.getMaximum() > 0;
    drawKnobFace (g, box, pos, fromCentre, s.findColour (Slider::rotarySliderFillColourId), s.isEnabled());
}

void LookAndFeel::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle, Slider& s)
{
    auto r = Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    const float cy = r.getCentreY();
    const auto col = s.findColour (Slider::trackColourId);
    g.setColour (Colours::white.withAlpha (0.10f));
    g.fillRoundedRectangle (r.getX(), cy - 2, r.getWidth(), 4, 2);
    if (s.isEnabled())
    {
        const float x0 = (s.getMinimum() < 0 && s.getMaximum() > 0) ? (float) s.getPositionOfValue (0.0) : r.getX();
        g.setColour (col.withAlpha (0.35f)); g.fillRoundedRectangle (Rectangle<float> (jmin (x0, pos), cy - 3.5f, std::abs (pos - x0), 7), 3.5f);
        g.setColour (col); g.fillRoundedRectangle (Rectangle<float> (jmin (x0, pos), cy - 2, std::abs (pos - x0), 4), 2);
    }
    auto knob = Rectangle<float> (16, 16).withCentre ({ pos, cy });
    g.setColour (Colours::black.withAlpha (0.4f)); g.fillEllipse (knob.translated (0, 1));
    g.setGradientFill (ColourGradient (Colours::white, 0, knob.getY(), Colour (0xffd9d2ee), 0, knob.getBottom(), false));
    if (! s.isEnabled()) g.setOpacity (0.5f);
    g.fillEllipse (knob);
}

void LookAndFeel::drawTooltip (Graphics& g, const String& t, int w, int h)
{
    auto r = Rectangle<float> ((float) w, (float) h);
    g.setColour (Colour (0xf2181424)); g.fillRoundedRectangle (r, 8.0f);
    g.setColour (Colour (0xffdccdff).withAlpha (0.18f)); g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
    g.setColour (textSoft); g.setFont (font (12.5f));
    g.drawFittedText (t, r.reduced (10, 6).toNearestInt(), Justification::centredLeft, 6);
}

Rectangle<int> LookAndFeel::getTooltipBounds (const String& t, Point<int> pos, Rectangle<int> parent)
{
    const int w = jmin (320, GlyphArrangement::getStringWidthInt (font (12.5f), t) + 24);
    const int lines = jmax (1, (GlyphArrangement::getStringWidthInt (font (12.5f), t) + 23) / 296 + 1);
    const int h = 12 + lines * 17;
    return Rectangle<int> (pos.x > parent.getCentreX() ? pos.x - (w + 12) : pos.x + 18,
                           pos.y > parent.getCentreY() ? pos.y - (h + 6) : pos.y + 8, w, h).constrainedWithin (parent);
}

void LookAndFeel::fillTextEditorBackground (Graphics& g, int w, int h, TextEditor&)
{
    g.setColour (Colours::black.withAlpha (0.25f)); g.fillRoundedRectangle (Rectangle<float> ((float) w, (float) h), 9.0f);
}

void LookAndFeel::drawTextEditorOutline (Graphics& g, int w, int h, TextEditor& e)
{
    g.setColour (e.hasKeyboardFocus (true) ? violet.withAlpha (0.6f) : hairline);
    g.drawRoundedRectangle (Rectangle<float> ((float) w, (float) h).reduced (0.5f), 9.0f, 1.0f);
}

void LookAndFeel::drawScrollbar (Graphics& g, ScrollBar&, int x, int y, int w, int h, bool vertical, int start, int size, bool over, bool)
{
    auto r = vertical ? Rectangle<float> ((float) x + w * 0.5f - 2, (float) start, 4, (float) size) : Rectangle<float> ((float) start, (float) y + h * 0.5f - 2, (float) size, 4);
    g.setColour (Colour (0xffdccdff).withAlpha (over ? 0.35f : 0.2f));
    g.fillRoundedRectangle (r, 2.0f);
}

// ---------------------------------------------------------------- controls
void IconButton::paintButton (Graphics& g, bool over, bool down)
{
    const bool on = getToggleState();
    const auto look = ! isEnabled() ? ButtonLook::dim : (on ? ButtonLook::on : (openLook ? ButtonLook::open : ButtonLook::normal));
    drawGlassButton (g, getLocalBounds().toFloat(), look, accent, over, down);
    auto r = getLocalBounds().toFloat();
    if (chevron) r.removeFromRight (12.0f);
    const auto col = ! isEnabled() ? textOff.withAlpha (0.7f) : (on || openLook ? accent.interpolatedWith (Colours::white, on ? 0.25f : 0.0f) : textMid);
    drawIcon (g, ic, Rectangle<float> (16, 16).withCentre (r.getCentre()), col);
    if (chevron) drawChevron (g, { (float) getWidth() - 11.0f, (float) getHeight() * 0.5f }, isEnabled() ? textMid : textOff);
}

void Switch::paintButton (Graphics& g, bool, bool)
{
    auto sw = getLocalBounds().toFloat().withSizeKeepingCentre (34.0f, 20.0f);
    const bool on = getToggleState();
    g.setColour (on ? violet.withAlpha (0.75f) : Colours::white.withAlpha (0.08f));
    g.fillRoundedRectangle (sw, 10.0f);
    if (on) { g.setColour (violet.withAlpha (0.25f)); g.drawRoundedRectangle (sw.expanded (1.5f), 11.5f, 2.0f); }
    g.setColour (on ? violet : Colour (0xffdccdff).withAlpha (0.18f));
    g.drawRoundedRectangle (sw, 10.0f, 1.0f);
    auto knob = Rectangle<float> (16, 16).withCentre ({ on ? sw.getRight() - 10.0f : sw.getX() + 10.0f, sw.getCentreY() });
    g.setColour (Colours::black.withAlpha (0.35f)); g.fillEllipse (knob.translated (0, 1));
    g.setGradientFill (ColourGradient (Colours::white, 0, knob.getY(), Colour (0xffd9d2ee), 0, knob.getBottom(), false));
    g.fillEllipse (knob);
}

void Segmented::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    drawGlassButton (g, r, ButtonLook::normal, accent, false, false, 10.0f);
    r = r.reduced (3.0f);
    const float w = r.getWidth() / (float) jmax (1, options.size());
    for (int i = 0; i < options.size(); ++i)
    {
        auto c = Rectangle<float> (r.getX() + w * (float) i, r.getY(), w, r.getHeight()).reduced (1.0f, 0);
        if (i == selected) drawGlassButton (g, c, ButtonLook::on, accent, false, false, 7.0f);
        g.setColour (i == selected ? Colours::white : textFaint);
        g.setFont (font (11.5f, true));
        g.drawFittedText (options[i], c.toNearestInt(), Justification::centred, 1, 0.8f);
    }
}

void Segmented::mouseDown (const MouseEvent& e)
{
    const int i = jlimit (0, options.size() - 1, (int) ((float) e.x / (float) getWidth() * (float) options.size()));
    setSelected (i, true);
}

void passKeysToHost (Component& c)
{
    for (auto* ch : c.getChildren())
    {
        if (dynamic_cast<TextEditor*> (ch) != nullptr) continue;
        ch->setWantsKeyboardFocus (false);
        ch->setMouseClickGrabsKeyboardFocus (false);
        passKeysToHost (*ch);
    }
}

void PopoverHost::show (std::unique_ptr<Component> c, Rectangle<int> anchor, bool alignRight, bool preferAbove)
{
    close();
    current = std::move (c);
    current->setWantsKeyboardFocus (false);
    current->setMouseClickGrabsKeyboardFocus (false);
    passKeysToHost (*current);
    setVisible (true);
    toFront (true);
    addAndMakeVisible (*current);
    auto b = current->getBounds().withPosition (alignRight ? anchor.getRight() - current->getWidth() : anchor.getX(), anchor.getBottom() + 6);
    if (preferAbove || b.getBottom() > getHeight() - 8) b.setY (anchor.getY() - 6 - b.getHeight());
    if (b.getY() < 8) b.setY (8);
    if (b.getBottom() > getHeight() - 8) b.setHeight (getHeight() - 8 - b.getY());
    b.setX (jlimit (8, jmax (8, getWidth() - b.getWidth() - 8), b.getX()));
    current->setBounds (b);
    grabKeyboardFocus();
}

void PopoverHost::close()
{
    if (current == nullptr) return;
    auto old = std::move (current);   // the content may be what asked to close
    removeChildComponent (old.get());
    setVisible (false);
    MessageManager::callAsync ([o = std::shared_ptr<Component> (std::move (old))] {});   // delete after the current event
    if (onClose) onClose();
}
} // namespace neon
