#pragma once
// Redesign 2 ("neon on black glass"): tokens, look and feel, icons, filter-shape glyphs and the small shared
// controls (glass buttons, switches, segmented choices, popovers). Taken from Potato EQ. The glass panel itself is
// pre-rendered artwork (Potato EQ's design/render/*.py) loaded from ArtData.
#include <juce_gui_basics/juce_gui_basics.h>

namespace neon
{
using juce::Colour;

// ---- tokens
inline const Colour page        { 0xff07060b };
inline const Colour violet      { 0xffa23cff };   // neon
inline const Colour core        { 0xffe6c8ff };
inline const Colour specLine    { 0xffd7b5ff };
inline const Colour screenTop   { 0xff151120 };
inline const Colour screenBot   { 0xff0b0912 };
inline const Colour text        { 0xfff3eeff };
inline const Colour textSoft    { 0xffe4dcff };
inline const Colour textMid     { 0xffcbbef2 };
inline const Colour textDim     { 0xffb9aedb };
inline const Colour textFaint   { 0xff9e94c2 };
inline const Colour textOff     { 0xff6e6590 };
inline const Colour rose        { 0xffff5fa8 };
inline const Colour hairline    { 0x24dccdff };   // rgba(220,205,255,0.14)

// band colours: violet, cyan, amber, rose, lime, ice (repeating)
inline Colour bandColour (int band)
{
    static const juce::uint32 c[] = { 0xffa23cff, 0xff2fd8ff, 0xffffb000, 0xffff5fa8, 0xffb6f24a, 0xffdce6ff };
    return Colour (c[((band % 6) + 6) % 6]);
}
inline Colour pale (Colour c, float k = 0.72f) { return c.interpolatedWith (juce::Colours::white, k); }

// ---- layout of the 1454 x 870 glass panel (artwork coordinates)
namespace layout
{
    constexpr int width = 1454, height = 870;
    inline const juce::Rectangle<int> analyzer { 143, 179, 914, 374 };
    inline const juce::Rectangle<int> dock     { 143, 637, 914, 96 };
    inline const juce::Rectangle<int> meter    { 1141, 179, 170, 554 };
    constexpr int headerCentre = 60;
    constexpr float windowRadius = 14.0f;
}

// ---- artwork
juce::Image panelImage (int theme, int state);   // theme 0 Topography, 1 Soft black pearl; state 0 off, 1 resting, 2 peak
juce::Image overlayImage (bool lit);             // sheet reflections over the windows
juce::Image knobImage();
juce::Image themeThumb (int theme);
inline const juce::StringArray themeNames { "Topography", "Soft black pearl" };

// ---- settings kept between sessions (theme default, interface size, favourites)
juce::PropertiesFile& globalSettings();
inline const std::array<float, 4> scales { 0.75f, 0.85f, 1.0f, 1.25f };
inline const juce::StringArray scaleNames { "75%", "85%", "100%", "125%" };

// ---- drawing helpers
// Inter, embedded (SIL Open Font License). Editors hold one of these so the typefaces live while any editor is open.
struct Faces { juce::Typeface::Ptr regular, bold; Faces(); };
juce::Font font (float h, bool bold = false);
void drawScreen (juce::Graphics&, juce::Rectangle<float>);   // dark window inside the tube
enum class ButtonLook { normal, on, open, dim };
void drawGlassButton (juce::Graphics&, juce::Rectangle<float>, ButtonLook, Colour accent, bool over, bool down, float radius = 9.0f);
void drawPopover (juce::Graphics&, juce::Rectangle<float>);
void drawChevron (juce::Graphics&, juce::Point<float> centre, Colour);
void drawKnobFace (juce::Graphics&, juce::Rectangle<float> box, float pos, bool fromCentre, Colour accent, bool enabled);
enum class Icon { prev, next, save, copy, undo, redo, cog, search, star, dynamic, sidechain, spectral, power, trash, more, stereo, check, autoEq };
juce::Path icon (Icon);                          // 16 x 16 box, to be stroked (star and check too)
void drawIcon (juce::Graphics&, Icon, juce::Rectangle<float>, Colour, float stroke = 1.6f, bool filled = false);

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();
    void drawButtonBackground (juce::Graphics&, juce::Button&, const Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int, int, int, int, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    void drawPopupMenuBackground (juce::Graphics&, int w, int h) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>&, bool sep, bool active, bool highlighted, bool ticked, bool hasSub,
                            const juce::String& text, const juce::String& shortcut, const juce::Drawable* icon, const Colour* textColour) override;
    int getPopupMenuBorderSize() override { return 7; }
    void getIdealPopupMenuItemSize (const juce::String& text, bool sep, int standardHeight, int& w, int& h) override;
    void drawPopupMenuSectionHeader (juce::Graphics&, const juce::Rectangle<int>&, const juce::String&) override;
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float min, float max, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawTooltip (juce::Graphics&, const juce::String&, int w, int h) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
    void fillTextEditorBackground (juce::Graphics&, int w, int h, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int w, int h, juce::TextEditor&) override;
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int w, int h, bool vertical, int thumbStart, int thumbSize, bool over, bool down) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return font (12.5f); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return font (12.0f, true); }
    juce::Font getLabelFont (juce::Label&) override { return font (12.5f); }
    juce::Font getPopupMenuFont() override { return font (13.0f); }
    juce::Font getAlertWindowMessageFont() override { return font (14.0f); }
};

// Glass button with an icon (optionally a toggle that lights up in its accent colour).
class IconButton : public juce::Button
{
public:
    IconButton (const juce::String& name, Icon i) : juce::Button (name), ic (i) { setTooltip (name); }
    void paintButton (juce::Graphics&, bool over, bool down) override;
    Icon ic;
    Colour accent = violet;
    bool chevron = false, openLook = false;
};

// Small on/off switch (label is drawn by whoever places it).
class Switch : public juce::ToggleButton
{
public:
    Switch() { setClickingTogglesState (true); }
    void paintButton (juce::Graphics&, bool over, bool down) override;
};

// Segmented choice: a row of options, one active.
class Segmented : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Segmented (juce::StringArray opts) : options (std::move (opts)) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void setSelected (int i, bool notify = false) { if (i != selected) { selected = i; repaint(); if (notify && onChange) onChange (i); } }
    int getSelected() const { return selected; }
    std::function<void (int)> onChange;
    juce::StringArray options;
    Colour accent = violet;
private:
    int selected = 0;
};

// Popovers (menus, sheets) float over the whole panel; clicking outside closes them.
// Keyboard: controls never take focus, so keys like the space bar go on to the host (FL Studio's play/stop).
// Text boxes still take focus while you type in them.
void passKeysToHost (juce::Component&);

class PopoverHost : public juce::Component
{
public:
    PopoverHost() { setInterceptsMouseClicks (true, true); setVisible (false); setWantsKeyboardFocus (true); }
    // anchor in host coordinates; the popover opens below the anchor (or above it if there is no room)
    void show (std::unique_ptr<juce::Component> content, juce::Rectangle<int> anchor, bool alignRight = false, bool preferAbove = false);
    void close();
    bool isOpen() const { return current != nullptr; }
    juce::Component* content() const { return current.get(); }
    void mouseDown (const juce::MouseEvent&) override { close(); }
    bool keyPressed (const juce::KeyPress& k) override { if (k == juce::KeyPress::escapeKey) { close(); return true; } return false; }
    std::function<void()> onClose;
private:
    std::unique_ptr<juce::Component> current;
};

// Glass panel that hosts popover content (draws the smoked glass background).
class PopoverPanel : public juce::Component
{
public:
    void paint (juce::Graphics& g) override { drawPopover (g, getLocalBounds().toFloat()); }
};
} // namespace neon
