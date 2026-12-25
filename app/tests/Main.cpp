// The test program for the code of the shell. JUCE must run before the first test and until the last one.
#include <catch2/catch_session.hpp>
#include <juce_gui_basics/juce_gui_basics.h>

int main(int argc, char** argv) {
    const juce::ScopedJuceInitialiser_GUI juceIsRunning;
    return Catch::Session().run(argc, argv);
}
