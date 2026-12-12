# Bass: the bass chain of the Castle Danger Mix System (from Leviathan)
juce_add_plugin(Bass
    COMPANY_NAME "Castle Danger"
    PRODUCT_NAME "Bass"
    BUNDLE_ID com.castledanger.mix.bass
    PLUGIN_MANUFACTURER_CODE Cdgr
    PLUGIN_CODE Mxb1
    FORMATS VST3 AU
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx EQ Dynamics
    AU_MAIN_TYPE kAudioUnitType_Effect)

target_sources(Bass PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_include_directories(Bass PRIVATE Source ${CDMS_SHARED})
target_compile_definitions(Bass PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(Bass
    PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# offline DSP + Oracle checks (no JUCE)
add_executable(bass_dsp_test test/dsp_test.cpp)
target_include_directories(bass_dsp_test PRIVATE Source)
add_executable(bass_oracle_probe test/oracle_probe.cpp)
target_include_directories(bass_oracle_probe PRIVATE Source)

# headless GUI snapshot (CI renders the editor to a PNG for review)
juce_add_console_app(BassSnapshot PRODUCT_NAME "BassSnapshot")
target_sources(BassSnapshot PRIVATE test/snapshot.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_include_directories(BassSnapshot PRIVATE Source ${CDMS_SHARED})
target_compile_definitions(BassSnapshot PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 "JucePlugin_VersionString=\"${PROJECT_VERSION}\"")
target_link_libraries(BassSnapshot PRIVATE juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)
