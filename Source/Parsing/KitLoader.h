#pragma once

#include "IKitParser.h"
#include "Core/KitRecipe.h"

#include <atomic>
#include <functional>

namespace kumdrums
{

/**
    Loads kits on a background thread: parse, then preload every sample head.

    Requests are "latest wins": asking for a new kit while one is loading
    cancels the old one. When a kit is ready, onLoaded runs **on the loader
    thread** with ownership of the kit; the processor then swaps it into the
    engine.

    Status getters are safe from any thread (the GUI polls them).
*/
class KitLoader final : private juce::Thread
{
public:
    enum class Status { Idle, Parsing, Loading, Ready, Failed };

    using Callback = std::function<void (std::unique_ptr<KitModel>)>;

    explicit KitLoader (Callback onLoaded);
    ~KitLoader() override;

    void load (const juce::File& kitFile, const ParseOptions& options = {});

    /** A base kit with pieces taken from other kits (see buildKit()). */
    void load (const KitRecipe& recipe, const ParseOptions& options = {});

    Status getStatus() const noexcept   { return status.load(); }
    float getProgress() const noexcept  { return progress.load(); }
    juce::String getStatusText() const;
    juce::StringArray getWarnings() const;
    juce::File getRequestedFile() const;

    /** Blocks until idle / ready / failed or the timeout expires (tests, offline renders). */
    bool waitUntilFinished (int timeoutMs) const;

private:
    void run() override;
    bool hasPendingRequest() const;
    void setStatus (Status s, const juce::String& text);

    Callback onLoaded;

    mutable juce::CriticalSection lock;
    KitRecipe pendingRecipe;
    juce::File requestedFile;
    ParseOptions pendingOptions;
    bool pending = false;
    juce::String statusText { "No kit" };
    juce::StringArray warnings;

    std::atomic<Status> status { Status::Idle };
    std::atomic<float> progress { 0.0f };
};

} // namespace kumdrums
