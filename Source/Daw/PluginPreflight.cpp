#include "PluginPreflight.h"
#include "../Shared/UserWorkspace.h"
#include "../Shared/Ui/UiLanguage.h"
#include <juce_cryptography/juce_cryptography.h>
#include <cstdlib>
#include <map>
#include <mutex>

namespace studio::preflight
{
namespace
{
constexpr int passed = 73; // A module calling exit(0) is not a successful return.
constexpr int maxBytes = 256 * 1024 * 1024;
bool worker = false;
std::mutex cacheLock;
std::map<juce::String, bool> results;

using Bytes = std::shared_ptr<const juce::MemoryBlock>;
juce::String digest(const Bytes& bytes)
{
    if (!bytes || bytes->isEmpty()) return {};
    return juce::SHA256(bytes->getData(), bytes->getSize()).toHexString();
}

bool writeBlock(juce::OutputStream& out, const Bytes& data)
{
    const auto size = data ? data->getSize() : 0;
    return size <= maxBytes && out.writeInt(static_cast<int>(size)) && (!size || out.write(data->getData(), size));
}

bool readBlock(juce::InputStream& in, Bytes& bytes)
{
    if (in.getNumBytesRemaining() < 4) return false;
    const auto size = in.readInt();
    if (size < 0 || size > maxBytes || size > in.getNumBytesRemaining()) return false;
    if (!size) return true;
    auto data = std::make_shared<juce::MemoryBlock>(static_cast<size_t>(size));
    if (in.read(data->getData(), size) != size) return false;
    bytes = std::move(data);
    return true;
}

bool launch(const juce::String& request, const std::atomic<bool>* cancelled, int timeout = 20000)
{
    juce::ChildProcess child;
    const auto app = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    if (!child.start(juce::StringArray{app.getFullPathName(), "--plugin-preflight", request}, 0))
        return false;
    const auto start = juce::Time::getMillisecondCounter();
    while (!child.waitForProcessToFinish(50))
    {
        if ((cancelled && cancelled->load()) ||
            juce::Time::getMillisecondCounter() - start >= static_cast<uint32_t>(timeout))
        {
            child.kill();
            child.waitForProcessToFinish(1000);
            return false;
        }
    }
    return child.getExitCode() == passed;
}

bool probe(const PluginSlot& slot, const juce::String& xml, double rate, const std::atomic<bool>* cancelled)
{
    const juce::TemporaryFile request(".udawprobe");
    {
        juce::FileOutputStream out(request.getFile());
        if (!out.openedOk() || !out.writeDouble(rate) || !out.writeString(xml) ||
            !out.writeString(slot.vst3ClassId) || !writeBlock(out, slot.savedState) ||
            !writeBlock(out, slot.vst3Preset)) return false;
        out.flush();
        if (out.getStatus().failed()) return false;
    }
    return launch(request.getFile().getFullPathName(), cancelled);
}
}

bool check(const PluginSlot& slot, const juce::PluginDescription& desc, double rate, juce::String& error,
           const std::atomic<bool>* cancelled)
{
    if (worker) return true;
    const juce::File module(desc.fileOrIdentifier);
    if (module.isAChildOf(studio::userWorkspace::bundledInserts())) return true;
    const auto xml = desc.createXml()->toString();
    const auto binary = module.isDirectory()
        ? module.getChildFile("Contents/x86_64-win").getChildFile(module.getFileName()) : module;
    const auto key = xml + "|" + juce::String(binary.getLastModificationTime().toMilliseconds()) +
        "|" + juce::String(rate, 6) + "|" + slot.vst3ClassId + "|" + digest(slot.savedState) + "|" + digest(slot.vst3Preset);
    std::optional<bool> success;
    {
        const std::scoped_lock lock(cacheLock);
        if (auto it = results.find(key); it != results.end()) success = it->second;
    }
    if (!success.has_value())
    {
        if (cancelled && cancelled->load()) return false;
        success = probe(slot, xml, rate, cancelled);
        if (cancelled && cancelled->load()) return false;
        const std::scoped_lock lock(cacheLock);
        if (results.size() >= 1024) results.clear();
        results[key] = *success;
    }
    if (!*success) error = trf("Plug-in {0} failed during initialization.", {slot.name});
    return *success;
}

void warm(const PluginSlot& slot, double rate, const std::atomic<bool>* cancelled)
{
    if (slot.live || (cancelled && cancelled->load())) return;
    const auto xml = juce::parseXML(slot.description);
    juce::PluginDescription desc;
    if (!xml || !desc.loadFromXml(*xml) || !PluginRuntime::isExternalFormat(desc) ||
        !juce::File::isAbsolutePath(desc.fileOrIdentifier)) return;
    const juce::File module(desc.fileOrIdentifier);
    if (!module.isAChildOf(studio::userWorkspace::bundledInserts()) && PluginRuntime::isInstalledModule(module))
    {
        juce::String ignored;
        check(slot, desc, rate, ignored, cancelled);
    }
}

int run(const juce::StringArray& args) try
{
    if (args.size() != 2) return 1;
   #if defined(UDAW_ENABLE_TESTS)
    if (args[1] == "test-exit") std::_Exit(0);
    if (args[1] == "test-hang") { juce::Thread::sleep(3000); return passed; }
   #endif
    if (!juce::File::isAbsolutePath(args[1])) return 1;
    const juce::File request(args[1]);
    if (!request.hasFileExtension("udawprobe") ||
        request.getParentDirectory() != juce::File::getSpecialLocation(juce::File::tempDirectory)) return 1;
    juce::FileInputStream in(request);
    if (!in.openedOk() || in.getTotalLength() > 2 * maxBytes + 1024 * 1024) return 1;
    const auto rate = in.readDouble();
    PluginSlot slot;
    slot.description = in.readString();
    slot.vst3ClassId = in.readString();
    const auto xml = juce::parseXML(slot.description);
    juce::PluginDescription desc;
    if (!(rate >= 1000 && rate <= 768000) || !xml || !desc.loadFromXml(*xml) ||
        !PluginRuntime::isExternalFormat(desc) || !juce::File::isAbsolutePath(desc.fileOrIdentifier) ||
        !PluginRuntime::isInstalledModule(juce::File(desc.fileOrIdentifier)) ||
        !readBlock(in, slot.savedState) || !readBlock(in, slot.vst3Preset) || !in.isExhausted()) return 1;
    slot.name = desc.name;
    worker = true;
    juce::String error;
    auto live = PluginRuntime::load(slot, rate, false, error, desc.isInstrument, false);
    if (!live) return 1;
    std::array<float, PluginRuntime::blockSize> left {}, right {};
    juce::MidiBuffer notes;
    for (int block = 0; block < 3; ++block)
    {
        left.fill(0);
        right.fill(0);
        if (block == 0 && !desc.isInstrument) left[0] = right[0] = 0.01f;
        live->process(left.data(), right.data(), PluginRuntime::blockSize, block * PluginRuntime::blockSize,
                      rate, {120, {}, {}}, desc.isInstrument ? &notes : nullptr);
        if (live->quarantined() || live->hasInvalidAudio()) return 1;
        for (size_t i = 0; i < left.size(); ++i)
            if (!std::isfinite(left[i]) || !std::isfinite(right[i])) return 1;
    }
    return passed;
}
catch (...) { return 1; }

#if defined(UDAW_ENABLE_TESTS)
bool exercise()
{
    if (launch("test-exit", nullptr) || launch("test-hang", nullptr, 250)) return false;
    const auto module = studio::userWorkspace::bundledInserts().getChildFile("uDAW Stereo Width.vst3");
    const auto descriptions = PluginRuntime::inspect(module, false);
    if (descriptions.isEmpty()) return false;
    PluginSlot slot;
    slot.description = descriptions.getReference(0).createXml()->toString();
    juce::String error;
    auto live = PluginRuntime::load(slot, 48000, false, error);
    if (!live) return false;
    slot.savedState = std::make_shared<const juce::MemoryBlock>(live->captureState());
    const auto before = digest(slot.savedState);
    return before.isNotEmpty() && probe(slot, slot.description, 48000, nullptr) && digest(slot.savedState) == before;
}
#endif
}
