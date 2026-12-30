#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <array>

// ReviChoir JP editor (SPEC section 6): dark panel, pale gold accent.
// Title is the plugin name ONLY (no vendor name, standing rule);
// version label bottom-right from the project version; no ON
// checkbox (instrument); Output knob bottom-right; A / ">" copy /
// B buttons (">" is ASCII on purpose: U+2192 showed as "..." in
// Studio One; width 28 px). Engine buttons, consonant / vowel
// buttons and the selected-syllable display share the processor's
// selection state with the MIDI selectors (last touched wins).

// Preset menu trigger - a plain juce::Button, NOT a ComboBox.
// Why: re-selecting the currently shown preset must re-apply
// it, but a stock ComboBox never fires onChange for an
// unchanged id (setSelectedId suppresses the notification).
// An earlier plugin first worked around that by overriding
// ComboBox::showPopup() to show the editor's own PopupMenu -
// which introduced a worse bug: every route to a ComboBox
// menu funnels through ComboBox::showPopupIfNotActive(),
// which latches the private menuActive flag and only calls
// showPopup() while it is false; only the STOCK showPopup
// clears the latch (finished callback -> hidePopup()), so the
// override left menuActive true forever and the menu opened
// exactly once. Corrected since: the trigger is a button
// carrying NO popup state - every click fires onClick, the
// editor shows its own PopupMenu (which reports EVERY chosen
// id, including the current preset, and 0 on dismiss), and
// the processor half (requestPresetReapply()) makes the
// re-apply land. Keep the two halves together, and do not
// "simplify" this back into a ComboBox.
class PresetMenuButton final : public juce::Button
{
public:
    PresetMenuButton() : juce::Button ({}) {}
    void setDisplayedText (const juce::String& text) { displayedText = text; repaint(); }
    juce::String getDisplayedText() const { return displayedText; }
    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        auto bounds = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xff2b2620));
        g.fillRoundedRectangle (bounds, 3.0f);
        g.setColour (juce::Colour (0xff8a7a5c));
        g.drawRoundedRectangle (bounds.reduced (0.5f), 3.0f, 1.0f);
        const float arrowW = 26.0f;
        g.setColour (highlighted || down ? juce::Colour (0xffd9b36c)
                                         : juce::Colour (0xffa08c66));
        juce::Path arrow;
        const float cx = bounds.getRight() - arrowW * 0.5f, cy = bounds.getCentreY();
        arrow.addTriangle (cx - 5.0f, cy - 3.0f, cx + 5.0f, cy - 3.0f, cx, cy + 4.0f);
        g.fillPath (arrow);
        g.setColour (juce::Colours::whitesmoke);
        g.setFont (juce::FontOptions (13.5f));
        g.drawText (displayedText, getLocalBounds().withWidth ((int) (bounds.getWidth() - arrowW - 4)).reduced (8, 0),
                    juce::Justification::centredLeft, true);
    }
private:
    juce::String displayedText;
};

class ReviChoirAudioProcessorEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ReviChoirAudioProcessorEditor (ReviChoirAudioProcessor& processor);
    ~ReviChoirAudioProcessorEditor() override;
    void paint (juce::Graphics& g) override;
    void resized() override;
    // Applies one preset-menu choice (factory / user / Save /
    // Delete item id, same ids as the menu carries). Called by
    // the editor's popup-result handler; public so the test
    // harness can drive the exact menu path headlessly.
    void applyPresetMenuChoice (int itemId);
    // The preset menu path: the trigger button's onClick calls
    // openPresetMenu() and nothing else (no latched state, so
    // it works on every click); the async result lands in
    // handlePresetMenuResult() (0 = dismissed, change nothing).
    // Public, with a presenter test hook, so the headless
    // tests can verify the menu opens repeatedly.
    void openPresetMenu();
    void handlePresetMenuResult (int result);
    int getPresetMenuOpenCount() const noexcept { return presetMenuOpenCount; }
    // Refreshes the preset trigger text, including the
    // "modified" asterisk (v1.0.2): while the current settings
    // differ from the loaded preset, the name is shown with
    // " *" appended. Called by the editor timer (knob edits,
    // A/B switches, host automation all track) and public so
    // the headless tests can drive the exact display path.
    void refreshPresetSelectionDisplay();
    juce::String getDisplayedPresetText() const { return presetBox.getDisplayedText(); }
    using PresetMenuPresenter = std::function<void (juce::PopupMenu, std::function<void (int)>)>;
    void setPresetMenuPresenter (PresetMenuPresenter presenter) { presetMenuPresenter = std::move (presenter); }
private:
    void timerCallback() override;
    void setupRotarySlider (juce::Slider& slider, juce::Label& label,
                            const juce::String& name);
    void setupSelectButton (juce::TextButton& button, const juce::String& text);
    void refreshSelectionButtons();
    int currentPresetMenuId();
    void rebuildPresetMenu();
    void saveUserPresetFlow();
    void deleteUserPresetFlow();
    void updateABButtons();

    ReviChoirAudioProcessor& audioProcessor;
    juce::Label titleLabel, presetLabel, versionLabel;
    PresetMenuButton presetBox;
    int displayedPresetId = 0;
    int presetMenuOpenCount = 0;
    PresetMenuPresenter presetMenuPresenter;
    juce::TextButton abButtonA { "A" }, abCopyButton, abButtonB { "B" };
    juce::TextButton panicButton { "PANIC" };
    juce::StringArray userPresetNames;
    juce::StringArray factoryPresetNames; // read from the preset parameter
    juce::String currentUserPresetName;
    int seenPresetDisplayVersion = 0;
    // Preset-modified asterisk reference (v1.0.2), reloaded
    // only when the displayed preset changes.
    keisoplug::ParameterSnapshot presetReference;
    bool presetReferenceValid = false;
    int presetReferenceId = 0;
    juce::String presetReferenceUserName;

    // Engine + syllable selection.
    std::array<juce::TextButton, 3> engineButtons;
    juce::Label engineCaption, syllableCaption, syllableLabel, hintLabel;
    juce::Label consonantCaption, vowelCaption;
    std::array<juce::TextButton, 15> consonantButtons;
    std::array<juce::TextButton, 5> vowelButtons;
    juce::TextButton palatalButton, moraicButton, smallTsuButton, breathButton;

    struct SliderWithLabel { juce::Slider slider; juce::Label label; };
    // Knob row 1 (tone + consonant), signal-flow order.
    SliderWithLabel formantSlider, bandwidthSlider, grainSlider, brightnessSlider;
    SliderWithLabel breathSlider, consLevelSlider, consTimeSlider, glideSlider;
    // Knob row 2 (ensemble + vibrato), Output at the right end.
    SliderWithLabel voicesSlider, detuneSlider, widthSlider;
    SliderWithLabel vibRateSlider, vibDepthSlider, velSensSlider;
    SliderWithLabel outputSlider;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::array<std::unique_ptr<SliderAttachment>, 15> attachments;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReviChoirAudioProcessorEditor)
};
