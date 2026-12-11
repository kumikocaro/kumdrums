#include "KitInstaller.h"

#include <juce_cryptography/juce_cryptography.h>

namespace kumdrums
{

KitInstaller::KitInstaller() : juce::Thread ("KumDrums Kit Installer") {}

KitInstaller::~KitInstaller()
{
    signalThreadShouldExit();
    stopThread (15000);
}

bool KitInstaller::isBusy() const noexcept
{
    const auto s = status.load();
    return s == Status::Downloading || s == Status::Verifying || s == Status::Extracting;
}

bool KitInstaller::install (const CatalogKit& kit)
{
    if (isBusy() || isThreadRunning())
        return false;

    {
        const juce::ScopedLock sl (lock);
        current = &kit;
    }

    progress.store (0.0f);
    setState (Status::Downloading, "Starting download");
    startThread (juce::Thread::Priority::low);
    return true;
}

void KitInstaller::cancel()
{
    signalThreadShouldExit();
}

juce::String KitInstaller::getKitId() const
{
    const juce::ScopedLock sl (lock);
    return current != nullptr ? juce::String (current->id) : juce::String();
}

juce::String KitInstaller::getMessage() const
{
    const juce::ScopedLock sl (lock);
    return message;
}

void KitInstaller::setState (Status s, const juce::String& text)
{
    const juce::ScopedLock sl (lock);
    message = text;
    status.store (s);
}

bool KitInstaller::download (const CatalogKit& kit, const juce::File& target)
{
    auto stream = juce::URL (kit.url).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                             .withConnectionTimeoutMs (20000)
                                                             .withNumRedirectsToFollow (5));
    if (stream == nullptr)
    {
        setState (Status::Failed, "Cannot connect to " + juce::URL (kit.url).getDomain());
        return false;
    }

    target.deleteFile();
    juce::FileOutputStream out (target, 1 << 20);
    if (! out.openedOk())
    {
        setState (Status::Failed, "Cannot write " + target.getFullPathName());
        return false;
    }

    const auto total = stream->getTotalLength() > 0 ? stream->getTotalLength() : kit.downloadBytes;
    juce::HeapBlock<char> buffer (1 << 20);
    juce::int64 received = 0;
    auto lastReport = juce::Time::getMillisecondCounter();
    juce::int64 lastBytes = 0;

    while (! stream->isExhausted())
    {
        if (threadShouldExit())
            return false;

        const int n = stream->read (buffer.get(), 1 << 20);
        if (n < 0)
            break;
        if (n == 0)
        {
            if (stream->isExhausted()) break;
            continue;
        }

        if (! out.write (buffer.get(), (size_t) n))
        {
            setState (Status::Failed, "Disk full while downloading");
            return false;
        }

        received += n;
        progress.store ((float) ((double) received / (double) juce::jmax<juce::int64> (1, total)));

        const auto now = juce::Time::getMillisecondCounter();
        if (now - lastReport > 500)
        {
            const double mbps = (double) (received - lastBytes) / (1024.0 * 1024.0) / ((now - lastReport) / 1000.0);
            setState (Status::Downloading, juce::String ((double) received / 1.0e9, 2) + " / "
                                               + juce::String ((double) total / 1.0e9, 2) + " GB  ("
                                               + juce::String (mbps, 1) + " MB/s)");
            lastReport = now;
            lastBytes = received;
        }
    }

    out.flush();

    if (received != total)
    {
        setState (Status::Failed, "Download incomplete (" + juce::String (received) + " of " + juce::String (total) + " bytes)");
        return false;
    }

    return true;
}

bool KitInstaller::extract (const juce::File& zip, const juce::File& destination)
{
    destination.createDirectory();

    // An external unzipper that handles zip64 (archives over 4 GB, like CrocellKit):
    // ditto on macOS, the tar.exe (bsdtar) every Windows 10/11 ships.
    auto runUnzipper = [this] (const juce::StringArray& command)
    {
        juce::ChildProcess unzip;
        if (! unzip.start (command, 0))
            return false;

        while (unzip.isRunning())
        {
            if (threadShouldExit())
            {
                unzip.kill();
                return false;
            }
            wait (200);
        }
        return unzip.getExitCode() == 0;
    };

   #if JUCE_MAC
    return runUnzipper ({ "/usr/bin/ditto", "-x", "-k", zip.getFullPathName(), destination.getFullPathName() });
   #else
   #if JUCE_WINDOWS
    const auto tar = juce::File::getSpecialLocation (juce::File::windowsSystemDirectory).getChildFile ("tar.exe");
    if (tar.existsAsFile())
        return runUnzipper ({ tar.getFullPathName(), "-x", "-f", zip.getFullPathName(), "-C", destination.getFullPathName() });
   #endif
    juce::ZipFile archive (zip);
    if (archive.getNumEntries() == 0)
        return false;

    for (int i = 0; i < archive.getNumEntries(); ++i)
    {
        if (threadShouldExit())
            return false;
        if (archive.uncompressEntry (i, destination).failed())
            return false;
        progress.store ((float) (i + 1) / (float) archive.getNumEntries());
    }
    return true;
   #endif
}

void KitInstaller::run()
{
    const CatalogKit* kit = nullptr;
    {
        const juce::ScopedLock sl (lock);
        kit = current;
    }

    if (kit == nullptr)
        return;

    const auto library = KitLibrary::getFolder();
    const auto downloads = library.getChildFile (".downloads");
    const auto zip = downloads.getChildFile (juce::String (kit->id) + ".zip");
    const auto destination = library.getChildFile (kit->id);

    library.createDirectory();
    downloads.createDirectory();

    // Room for the zip plus the extracted kit (about 1.6x the zip)
    const auto needed = (juce::int64) ((double) kit->downloadBytes * 2.7);
    if (library.getBytesFreeOnVolume() < needed)
    {
        setState (Status::Failed, "Not enough disk space: needs " + juce::String ((double) needed / 1.0e9, 1) + " GB free");
        return;
    }

    auto cleanUp = [&] { zip.deleteFile(); };

    if (! download (*kit, zip))
    {
        cleanUp();
        if (threadShouldExit())
            setState (Status::Cancelled, "Download cancelled");
        return;
    }

    setState (Status::Verifying, "Checking the file (MD5)");
    progress.store (1.0f);
    const auto md5 = juce::MD5 (zip).toHexString();

    if (! md5.equalsIgnoreCase (kit->md5))
    {
        cleanUp();
        setState (Status::Failed, "The download is damaged (MD5 does not match); try again");
        return;
    }

    setState (Status::Extracting, "Unpacking into " + destination.getFullPathName());

    if (! extract (zip, destination))
    {
        cleanUp();
        if (threadShouldExit())
        {
            destination.deleteRecursively();
            setState (Status::Cancelled, "Install cancelled");
        }
        else
        {
            setState (Status::Failed, "Could not unpack the kit");
        }
        return;
    }

    cleanUp();

    const auto kits = KitLibrary::scan (library);
    std::vector<LibraryKit> mine;
    for (auto& k : kits)
        if (k.file.isAChildOf (destination))
            mine.push_back (k);

    const auto toLoad = KitLibrary::chooseDefault (mine);
    setState (Status::Done, juce::String (kit->name) + " installed");

    if (onInstalled)
        onInstalled (toLoad);
}

} // namespace kumdrums
