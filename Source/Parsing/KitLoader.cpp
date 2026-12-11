#include "KitLoader.h"
#include "KitMerger.h"

namespace kumdrums
{

KitLoader::KitLoader (Callback callback)
    : juce::Thread ("KumDrums Kit Loader"),
      onLoaded (std::move (callback))
{
    startThread (juce::Thread::Priority::normal);
}

KitLoader::~KitLoader()
{
    signalThreadShouldExit();
    notify();
    stopThread (10000);
}

void KitLoader::load (const juce::File& kitFile, const ParseOptions& options)
{
    KitRecipe recipe;
    recipe.base = kitFile;
    load (recipe, options);
}

void KitLoader::load (const KitRecipe& recipe, const ParseOptions& options)
{
    {
        const juce::ScopedLock sl (lock);
        pendingRecipe = recipe;
        requestedFile = recipe.base;
        pendingOptions = options;
        pending = true;
    }

    setStatus (Status::Parsing, "Reading " + recipe.base.getFileName());
    notify();
}

juce::String KitLoader::getStatusText() const
{
    const juce::ScopedLock sl (lock);
    return statusText;
}

juce::StringArray KitLoader::getWarnings() const
{
    const juce::ScopedLock sl (lock);
    return warnings;
}

juce::File KitLoader::getRequestedFile() const
{
    const juce::ScopedLock sl (lock);
    return requestedFile;
}

bool KitLoader::hasPendingRequest() const
{
    const juce::ScopedLock sl (lock);
    return pending;
}

void KitLoader::setStatus (Status s, const juce::String& text)
{
    const juce::ScopedLock sl (lock);
    statusText = text;
    status.store (s);
}

bool KitLoader::waitUntilFinished (int timeoutMs) const
{
    const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;

    while (juce::Time::getMillisecondCounter() < deadline)
    {
        const auto s = status.load();
        if (! hasPendingRequest() && (s == Status::Idle || s == Status::Ready || s == Status::Failed))
            return true;

        juce::Thread::sleep (5);
    }

    return false;
}

void KitLoader::run()
{
    while (! threadShouldExit())
    {
        KitRecipe recipe;
        ParseOptions options;

        {
            const juce::ScopedLock sl (lock);
            if (pending)
            {
                recipe = pendingRecipe;
                options = pendingOptions;
                pending = false;
            }
        }

        if (recipe.base == juce::File())
        {
            wait (-1);
            continue;
        }

        progress.store (0.0f);
        setStatus (Status::Parsing, "Reading " + recipe.base.getFileName()
                                        + (recipe.hasCustomPieces() ? juce::String (" + custom pieces") : juce::String()));

        auto result = buildKit (recipe, options);

        if (! result.ok())
        {
            setStatus (Status::Failed, result.error);
            continue;
        }

        if (hasPendingRequest() || threadShouldExit())
            continue;   // superseded

        auto& kit = *result.kit;
        setStatus (Status::Loading, "Loading " + kit.name);

        const auto load = kit.samples->loadAll ([this] (float p)
        {
            progress.store (p);
            return ! threadShouldExit() && ! hasPendingRequest();
        });

        if (load.cancelled)
            continue;

        if (load.numLoaded == 0)
        {
            setStatus (Status::Failed, "No sample could be loaded. " + load.errors.joinIntoString ("; "));
            continue;
        }

        juce::StringArray allWarnings (kit.warnings);
        allWarnings.addArray (load.errors);

        if (load.budgetExceeded)
            allWarnings.add ("Kit is larger than the RAM budget even with the minimum preload ("
                             + juce::String (load.preloadFrames) + " frames per file)");

        const auto summary = kit.name + "  /  " + juce::String (kit.instruments.size()) + " instruments  /  "
                           + juce::String (kit.samples->size()) + " files  /  "
                           + juce::String (juce::roundToInt ((double) kit.samples->getResidentBytes() / (1024.0 * 1024.0))) + " MB in RAM";

        if (onLoaded)
            onLoaded (std::move (result.kit));

        {
            const juce::ScopedLock sl (lock);
            warnings = allWarnings;
        }

        progress.store (1.0f);
        setStatus (Status::Ready, summary);
    }
}

} // namespace kumdrums
