#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "CDUpdate.h"
#include "MixBusStrip.h"

// The rusty Castle Danger look, shared with Possessed
class MakaraLookAndFeel : public juce::LookAndFeel_V4
{
public:
    MakaraLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getTextButtonFont (juce::TextButton&, int h) override;
    juce::Font getLabelFont (juce::Label& l) override { return l.getFont(); }
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool hi, bool down) override;
    juce::Image rustDisc;
};

// Glowing power switch with a lamp (stage ON switches, DELTA)
class PowerButton : public juce::ToggleButton
{
public:
    explicit PowerButton (const juce::String& label = "ON") : juce::ToggleButton (label) {}
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
};

// The Makara in the porthole: a sea-beast's head whose jaws snap open on each hit and whose eye glows with the level.
class MakaraJaws : public juce::Component
{
public:
    void update (float level, float dt);
    void paint (juce::Graphics&) override;
private:
    float glow = 0.3f, jaw = 0.1f, snap = 0, lastDb = -80, blinkTimer = 4.0f, blinkPhase = -1.0f, time = 0;
    juce::Random rnd;
};

// THE DEEP: the input spectrum, what comes out, and what RING is cutting right now (the red curve)
class DepthsView : public juce::Component
{
public:
    explicit DepthsView (MakaraProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void refresh();
private:
    float xForHz (float hz) const;
    float yForDb (float db) const;
    MakaraProcessor& proc;
    std::array<float, makara::Engine::kDisplayPoints> in {}, out {}, cut {};
    bool primed = false;
};

// THE ORACLE: listens to the drums coming in and says what to fix at the source
class OraclePanel : public juce::Component
{
public:
    explicit OraclePanel (MakaraProcessor& p);
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();   // ~5 times a second
private:
    MakaraProcessor& proc;
    makara::Reading reading;
    juce::TextButton listenButton { "START OVER" }, learnButton { "AUTO-SET" };
    juce::uint32 autoSetDoneUntil = 0;   // the button reads AUTO-SET DONE until then
    juce::Rectangle<int> lampArea, gainArea, textArea, statusArea;
    int lastSource = -1;
    juce::String lastKey;
    bool justLearned = false;
    float learnFlash = 0;
    friend class MakaraEditor;
};

class PresetMenu : public juce::ComboBox
{
public:
    std::function<void (int)> onPick;
    void showPopup() override;
};

class PresetDialog : public juce::Component
{
public:
    PresetDialog (const juce::String& title, const juce::String& message, bool withTextField,
                  const juce::String& initialText, juce::StringArray buttons,
                  std::function<void (int buttonIndex, const juce::String& text)> onClose);
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void parentHierarchyChanged() override;
    void mouseDown (const juce::MouseEvent&) override {}
private:
    void finish (int index);
    juce::String title, message;
    juce::TextEditor field;
    bool hasField;
    juce::OwnedArray<juce::TextButton> buttons;
    std::function<void (int, const juce::String&)> onClose;
    juce::Rectangle<int> panel;
};

class MakaraEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit MakaraEditor (MakaraProcessor&);
    ~MakaraEditor() override;
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void refreshForSnapshot() { for (int i = 0; i < 12; ++i) timerCallback(); }   // headless tests

private:
    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    };
    struct Plate
    {
        juce::String title;
        std::vector<Knob*> knobs;
        std::vector<PowerButton*> switches;   // in the title bar, right side
        juce::Rectangle<int> bounds, grBar;
        std::atomic<float>* gr = nullptr;     // gain reduction shown in the title bar
        bool wasOn = false;
        bool on() const { for (auto* s : switches) if (s->getToggleState()) return true; return switches.empty(); }
    };

    Knob* makeKnob (const juce::String& id, const juce::String& text);
    PowerButton* makeSwitch (const juce::String& id, const juce::String& text, const juce::String& tip);
    void layoutPlate (Plate&, juce::Rectangle<int>);
    void timerCallback() override;
    void buildBackground();
    static juce::String tipFor (const juce::String& id);

    MakaraProcessor& proc;
    MakaraLookAndFeel lnf;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<std::unique_ptr<PowerButton>> switches;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> switchAtts;
    std::vector<Plate> plates;

    MakaraJaws eye;
    DepthsView depths { proc };
    OraclePanel oracle { proc };
    PowerButton* deltaButton = nullptr;

    PresetMenu presetBox;
    juce::ComboBox sourceBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> sourceAtt;
    juce::Rectangle<int> sourceArea;
    juce::TextButton prevButton { "<" }, nextButton { ">" }, saveButton { "SAVE" }, openButton { "OPEN" }, deleteButton { "DELETE" };
    juce::Array<juce::File> userFiles;
    int lastPresetVersion = -1;
    std::unique_ptr<PresetDialog> dialog;
    static constexpr int kUserIdBase = 1001;
    void refreshPresetBox();
    void stepPreset (int delta);
    void promptSave();
    void confirmDelete();
    void openPresetFolder();
    void showDialog (const juce::String& title, const juce::String& message, bool withTextField, const juce::String& initialText,
                     juce::StringArray buttons, std::function<void (int, const juce::String&)> onResult);
    void showMessage (const juce::String& title, const juce::String& text);

    juce::TooltipWindow tooltipWindow { this, 500 };
    cdupdate::Badge updateBadge { "mix-drums", JucePlugin_VersionString, "https://castledangermusic.com/vst/#mix-system-package" };   // the Mix System ships as one package
    std::unique_ptr<mixfit::MixBusStrip> mixStrip;   // MIX BUS: link lamp, ROLE, what Mix Bus set here

    juce::Image background, logoImage;
    juce::Rectangle<int> eyeWell, logoArea, badgeArea, crestArea, presetArea, stripeArea, depthsArea, oracleArea, meterArea;
    std::array<juce::Rectangle<int>, 2> bandAreas;
    float flicker = 0, inMeter = 0, outMeter = 0;
    int tick = 0;
    bool lastDelta = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MakaraEditor)
};
