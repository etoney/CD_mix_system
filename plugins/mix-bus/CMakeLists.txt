# Mix Bus: the master bus of the Castle Danger Mix System.
# The Master's listening and planning, with Cutthroat (clipper) and Dominatrix (glue) as stages inside it.
juce_add_binary_data(MixBusData SOURCES Profiles/factory.json)

set(MIXBUS_DEFS JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0
                JUCE_USE_MP3AUDIOFORMAT=1 JUCE_USE_FLAC=1 JUCE_USE_OGGVORBIS=1)

juce_add_plugin(MixBus
    COMPANY_NAME "Castle Danger"
    PRODUCT_NAME "Mix Bus"
    BUNDLE_ID com.castledanger.mix.mixbus
    PLUGIN_MANUFACTURER_CODE Cdgr
    PLUGIN_CODE Mxm1
    FORMATS VST3 AU
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx Mastering Analyzer
    AU_MAIN_TYPE kAudioUnitType_Effect)

target_sources(MixBus PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_include_directories(MixBus PRIVATE Source ${CDMS_SHARED})
target_compile_definitions(MixBus PUBLIC ${MIXBUS_DEFS})
target_link_libraries(MixBus
    PRIVATE MixBusData juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# headless checks (analysis, profiles, planning, processor) + GUI render
juce_add_console_app(MixBusSnapshot PRODUCT_NAME "MixBusSnapshot")
target_sources(MixBusSnapshot PRIVATE test/snapshot.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_include_directories(MixBusSnapshot PRIVATE Source ${CDMS_SHARED})
target_compile_definitions(MixBusSnapshot PRIVATE ${MIXBUS_DEFS} JUCE_MODAL_LOOPS_PERMITTED=1 "JucePlugin_VersionString=\"${PROJECT_VERSION}\"")
target_link_libraries(MixBusSnapshot PRIVATE MixBusData juce::juce_audio_processors juce::juce_audio_formats juce::juce_gui_basics juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)

# Mix Bus on the real link outside a DAW: Overlord's end-to-end tests drive it (overlord/tests/test_mix_system_e2e.py)
juce_add_console_app(MixBusLinkHost PRODUCT_NAME "MixBusLinkHost")
target_sources(MixBusLinkHost PRIVATE test/linkhost.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_include_directories(MixBusLinkHost PRIVATE Source ${CDMS_SHARED})
target_compile_definitions(MixBusLinkHost PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 ${MIXBUS_DEFS} "JucePlugin_VersionString=\"${PROJECT_VERSION}\"")
target_link_libraries(MixBusLinkHost PRIVATE MixBusData juce::juce_audio_processors juce::juce_audio_formats juce::juce_gui_basics juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)
