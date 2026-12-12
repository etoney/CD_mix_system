#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "CDUpdate.h"
#include "MixBusStrip.h"

// The rusty Castle Danger look, shared with Possessed
class KrakenLookAndFeel : public juce::LookAndFeel_V4
{
public:
    KrakenLookAndFeel();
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

// The kraken's eye in the porthole: a slit pupil that wanders, blinks and glows with the signal.
class KrakenEye : public juce::Component
{
public:
    void update (float level, float dt);
    void paint (juce::Graphics&) override;
private:
    float glow = 0.3f, open = 1.0f, blinkTimer = 4.0f, blinkPhase = -1.0f, time = 0;
    float lookX = 0, lookTargetX = 0, lookY = 0, lookTargetY = 0, lookTimer = 1.0f;
    juce::Random rnd;
};

// THE DEPTHS: the input spectrum, what comes out, and what RESONANCE is cutting right now (the red curve)
class DepthsView : public juce::Component
{
public:
    explicit DepthsView (KrakenProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void refresh();
private:
    float xForHz (float hz) const;
    float yForDb (float db) const;
    KrakenProcessor& proc;
    std::array<float, kraken::Engine::kDisplayPoints> in {}, out {}, cut {};
    bool primed = false;
};

// THE ORACLE: listens to what comes in from the amp sim and says what to fix there
class OraclePanel : public juce::Component
{
public:
    explicit OraclePanel (KrakenProcessor& p);
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();   // ~5 times a second
private:
    KrakenProcessor& proc;
    kraken::Reading reading;
    juce::TextButton listenButton { "START OVER" }, learnButton { "AUTO-SET" };
    juce::uint32 autoSetDoneUntil = 0;   // the button reads AUTO-SET DONE until then
    juce::Rectangle<int> lampArea, gainArea, textArea, statusArea;
    juce::String lastKey;
    bool justLearned = false;
    float learnFlash = 0;
    friend class KrakenEditor;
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

class KrakenEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit KrakenEditor (KrakenProcessor&);
    ~KrakenEditor() override;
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

    KrakenProcessor& proc;
    KrakenLookAndFeel lnf;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<std::unique_ptr<PowerButton>> switches;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> switchAtts;
    std::vector<Plate> plates;

    KrakenEye eye;
    DepthsView depths { proc };
    OraclePanel oracle { proc };
    PowerButton* deltaButton = nullptr;

    PresetMenu presetBox;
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
    cdupdate::Badge updateBadge { "mix-guitar", JucePlugin_VersionString, "https://castledangermusic.com/vst/#mix-system-package" };   // the Mix System ships as one package
    std::unique_ptr<mixfit::MixBusStrip> mixStrip;   // MIX BUS: link lamp, ROLE, what Mix Bus set here

    juce::Image background, logoImage;
    juce::Rectangle<int> eyeWell, logoArea, badgeArea, crestArea, presetArea, stripeArea, depthsArea, oracleArea, meterArea;
    std::array<juce::Rectangle<int>, 2> bandAreas;
    float flicker = 0, inMeter = 0, outMeter = 0;
    int tick = 0;
    bool lastDelta = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KrakenEditor)
};
