// octet_ui_snapshot: writes pictures of the editor to PNG files, without a window or a host.
//
//     octet_ui_snapshot folder [session.octet]
//
// Without a session file, the pictures show the example session.
#include "plugin/PluginProcessor.h"
#include <CoreFoundation/CoreFoundation.h>
#include <iostream>
#include <juce_audio_utils/juce_audio_utils.h>

extern juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace {

constexpr int kBlockSize = 512;
constexpr double kSampleRate = 48000.0;
constexpr int kBlocks = 330; // about 3.5 seconds, so that the play line and the meters show something
constexpr juce::Point<int> kSizes[] = {{800, 512}, {1180, 760}, {1600, 1024}};

/// Without a shell, the editor hides the button "Session" of the standalone app.
class EmptyShell final : public octet::StandaloneShell {
    juce::PopupMenu createSessionMenu() override { return {}; }
};

bool writePicture(juce::Component& editor, const juce::File& file) {
    const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, 2.0f);
    file.deleteFile();
    juce::FileOutputStream stream(file);
    return stream.openedOk() && juce::PNGImageFormat().writeImageToStream(image, stream);
}

void play(octet::PluginProcessor& processor) {
    processor.transport().play();
    juce::AudioBuffer<float> audio(processor.getTotalNumOutputChannels(), kBlockSize);
    juce::MidiBuffer midi;
    for (int i = 0; i < kBlocks; ++i)
        processor.processBlock(audio, midi);
}

int writePictures(const juce::File& folder, const juce::File& session) {
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    const std::unique_ptr<juce::AudioProcessor> plugin(createPluginFilter());
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    auto& processor = dynamic_cast<octet::PluginProcessor&>(*plugin);
    if (session != juce::File() && !processor.loadSessionText(session.loadFileAsString().toStdString())) {
        std::cerr << processor.notice() << "\n";
        return 1;
    }
    processor.setPlayConfigDetails(0, 2, kSampleRate, kBlockSize);
    processor.prepareToPlay(kSampleRate, kBlockSize);

    EmptyShell shell;
    processor.setShell(&shell);
    int result = 0;
    const std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditorAndMakeActive());
    for (const auto size : kSizes) {
        editor->setSize(size.x, size.y);
        play(processor);
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.3, false); // the timers update the views
        const auto name = juce::String(size.x) + "x" + juce::String(size.y);
        const auto file = folder.getChildFile("octet-" + name + ".png");
        if (!writePicture(*editor, file))
            result = 1;
        std::cout << (result == 0 ? "Written: " : "Not written: ") << file.getFullPathName() << "\n";
    }
    processor.editorBeingDeleted(editor.get());
    processor.setShell(nullptr);
    return result;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2 || argc > 3) {
        std::cerr << "Use: octet_ui_snapshot folder [session.octet]\n";
        return 2;
    }
    const juce::ScopedJuceInitialiser_GUI juceIsRunning;
    const auto current = juce::File::getCurrentWorkingDirectory();
    const auto folder = current.getChildFile(juce::String::fromUTF8(argv[1]));
    const auto session = argc == 3 ? current.getChildFile(juce::String::fromUTF8(argv[2])) : juce::File();
    if (!folder.createDirectory()) {
        std::cerr << "Cannot make the folder.\n";
        return 1;
    }
    return writePictures(folder, session);
}
