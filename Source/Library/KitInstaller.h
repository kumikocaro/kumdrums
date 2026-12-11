#pragma once

#include "KitCatalog.h"
#include "KitLibrary.h"

#include <atomic>
#include <functional>

namespace kumdrums
{

/**
    Downloads and installs a catalog kit on a background thread:

      download (resumable progress, cancel) -> verify MD5 -> extract into the
      library -> delete the zip -> onInstalled(kit file to load)

    One install at a time. Status getters are safe from any thread.
*/
class KitInstaller final : private juce::Thread
{
public:
    enum class Status { Idle, Downloading, Verifying, Extracting, Done, Failed, Cancelled };

    /** Runs on the installer thread with the kit file to load (may be empty). */
    std::function<void (const juce::File&)> onInstalled;

    KitInstaller();
    ~KitInstaller() override;

    /** Starts installing; false if another install is running. */
    bool install (const CatalogKit& kit);
    void cancel();

    Status getStatus() const noexcept           { return status.load(); }
    float getProgress() const noexcept          { return progress.load(); }
    juce::String getKitId() const;
    juce::String getMessage() const;
    bool isBusy() const noexcept;

private:
    void run() override;
    void setState (Status s, const juce::String& message);
    bool download (const CatalogKit& kit, const juce::File& target);
    bool extract (const juce::File& zip, const juce::File& destination);

    mutable juce::CriticalSection lock;
    const CatalogKit* current = nullptr;
    juce::String message;
    std::atomic<Status> status { Status::Idle };
    std::atomic<float> progress { 0.0f };
};

} // namespace kumdrums
