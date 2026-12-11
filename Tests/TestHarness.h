#pragma once

#include <juce_core/juce_core.h>

#include <cstdio>

// Exact float comparisons in tests are intentional.
#pragma clang diagnostic ignored "-Wfloat-equal"

void runStreamingTests (const juce::File& tempDir);
void runParserTests (const juce::File& tempDir);
void runVoiceTests (const juce::File& tempDir);
void runProcessorTests (const juce::File& tempDir);

namespace kumdrums::test
{
    inline int failures = 0;
}

#define CHECK(cond, ...)                                                    \
    do {                                                                    \
        if (! (cond)) {                                                     \
            ++kumdrums::test::failures;                                         \
            std::printf ("  FAIL %s:%d  %s  ", __FILE__, __LINE__, #cond);  \
            std::printf (__VA_ARGS__);                                      \
            std::printf ("\n");                                             \
        }                                                                   \
    } while (false)
