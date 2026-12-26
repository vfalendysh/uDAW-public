#include "ProjectInternal.h"
#include "PluginCapture.h"
#include "../ProjectFiles.h"
#include <miniz.h>
#include <algorithm>
#include <filesystem>
#include <map>
#include <set>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

using namespace udaw::project;

namespace
{
struct ArchiveTarget
{
    bool exists = false;
    juce::uint64 id = 0;
    std::uintmax_t size = 0;
    std::filesystem::file_time_type modified {};
    bool operator==(const ArchiveTarget&) const = default;
};

std::optional<ArchiveTarget> archiveTarget(const juce::File& file)
{
    namespace fs = std::filesystem;
    const auto path = fs::u8path(file.getFullPathName().toStdString());
    std::error_code error;
    const auto status = fs::symlink_status(path, error);
    if (status.type() == fs::file_type::not_found) return ArchiveTarget{};
    if (error || !fs::is_regular_file(status)) return {};
    const auto id = file.getFileIdentifier();
    const auto size = fs::file_size(path, error);
    if (error) return {};
    const auto modified = fs::last_write_time(path, error);
    if (error) return {};
    return ArchiveTarget{true, id, size, modified};
}

bool publishArchive(const juce::File& source, const juce::File& destination, bool replacing)
{
    // A newly created file has no overwrite consent. JUCE's moveFileTo deletes
    // a file that appears between its existence check and the move.
   #if JUCE_WINDOWS
    const auto& from = source.getFullPathName();
    const auto& to = destination.getFullPathName();
    if (!replacing) return MoveFileW(from.toWideCharPointer(), to.toWideCharPointer()) != 0;
    return ReplaceFileW(to.toWideCharPointer(), from.toWideCharPointer(), nullptr,
                        REPLACEFILE_IGNORE_MERGE_ERRORS | REPLACEFILE_IGNORE_ACL_ERRORS, nullptr, nullptr) != 0;
   #else
    if (replacing) return source.replaceFileIn(destination);
    std::error_code error;
    std::filesystem::create_hard_link(std::filesystem::u8path(source.getFullPathName().toStdString()),
                                      std::filesystem::u8path(destination.getFullPathName().toStdString()), error);
    return !error;
   #endif
}
}

std::function<bool()> udaw::project::archiveDestinationCheck(const juce::File& file)
{
    return [file, expected = archiveTarget(file)] { return expected && archiveTarget(file) == expected; };
}

juce::String Session::savePortableProject(const juce::File& source, const juce::File& destination,
                                          const ProjectView& view, bool* historyTrimmed) const
{
    return writeProjectManifest(destination, destination, true, view, historyTrimmed, {}, ProjectSaveMode::portable, nullptr, source);
}

Session::PortableArchive::~PortableArchive()
{
    const auto root = staging.getFile();
    if (ownsStaging && root.isAChildOf(juce::File::getSpecialLocation(juce::File::tempDirectory)))
        root.deleteRecursively();
}

juce::String Session::PortableArchive::collect(const Session& session, const juce::File& source, const ProjectView& view)
try
{
    return collect(session.prepareProjectSave(ProjectSaveMode::portable), source, view);
}
catch (const PluginCaptureError& error)
{
    return error.message;
}

juce::String Session::PortableArchive::collect(const ProjectSaveSnapshot& snapshot, const juce::File& source, const ProjectView& view)
{
    if (snapshot.continueWriting && !snapshot.continueWriting()) return "Export cancelled.";
    if (ownsStaging || staging.getFile().exists() || staging.getFile().createDirectory().failed())
        return "Could not prepare the portable project.";
    ownsStaging = true;
    const auto manifest = staging.getFile().getChildFile(studio::projectFiles::manifest);
    if (auto error = Session::savePreparedProject(snapshot, manifest, true, view, &historyTrimmed, ProjectSaveMode::portable, source); error.isNotEmpty())
        return error;
    if (source != juce::File{})
    {
        loops = source.getSiblingFile("Loops");
        const auto original = readProjectManifest(source);
        const auto title = original.getProperty("title", {}).toString();
        if (title.isNotEmpty()) return renameProject(manifest, title);
    }
    return {};
}

juce::String Session::PortableArchive::write(const std::function<bool()>& continueWriting) const
{
    const auto cancelled = [&] { return continueWriting && !continueWriting(); };
    // Acquire this guard before the first progress callback releases the
    // chooser's guard. The two checks must overlap across the handoff.
    const auto expected = archiveTarget(destination);
    if (cancelled()) return "Export cancelled.";
    if (!expected) return archiveConflict;
    const auto root = staging.getFile();
    if (!root.getChildFile(studio::projectFiles::manifest).existsAsFile() || !destination.hasFileExtension(".zip"))
        return "Could not prepare the portable project.";

    std::vector<std::pair<juce::File, juce::String>> contents;
    const auto collectFiles = [&](const juce::File& folder, const juce::String& prefix) {
        if (!folder.isDirectory() || folder.isSymbolicLink()) return;
        for (const auto& entry : juce::RangedDirectoryIterator(folder, true, "*", juce::File::findFiles, juce::File::FollowSymlinks::no))
        {
            if (cancelled()) return;
            const auto& file = entry.getFile();
            if (file != destination && !file.isSymbolicLink())
                contents.emplace_back(file, prefix + file.getRelativePathFrom(folder).replaceCharacter(juce::File::getSeparatorChar(), '/'));
        }
    };
    collectFiles(root, {});
    if (loops != juce::File{}) collectFiles(loops, "Loops/");
    if (cancelled()) return "Export cancelled.";

    // Allow space for compression overhead and the headers before deciding whether to use ZIP64.
    constexpr uint64_t classicLimit = UINT32_MAX;
    uint64_t sizeEstimate = 0;
    for (const auto& [file, path] : contents)
    {
        if (cancelled()) return "Export cancelled.";
        const auto length = static_cast<uint64_t>(std::max<juce::int64>(0, file.getSize()));
        sizeEstimate += std::min(length, classicLimit) + std::min(length, classicLimit) / 16 +
                        256 + 2 * path.getNumBytesAsUTF8();
        if (sizeEstimate >= classicLimit) break;
    }
    const auto zipFlags = sizeEstimate >= classicLimit || contents.size() >= UINT16_MAX ? MZ_ZIP_FLAG_WRITE_ZIP64 : 0;

    juce::TemporaryFile temporary(destination);
    {
        auto output = temporary.getFile().createOutputStream();
        if (!output) return "Could not write the portable project ZIP.";
        mz_zip_archive archive {};
        archive.m_pIO_opaque = output.get();
        archive.m_pWrite = [](void* context, mz_uint64 offset, const void* data, size_t size) -> size_t {
            auto& stream = *static_cast<juce::FileOutputStream*>(context);
            const auto position = static_cast<juce::int64>(offset);
            return (position == stream.getPosition() || stream.setPosition(position)) && stream.write(data, size) ? size : 0;
        };
        if (!mz_zip_writer_init_v2(&archive, 0, zipFlags)) return "Could not write the portable project ZIP.";
        const juce::ScopeGuard end{[&] { mz_zip_writer_end(&archive); }};
        for (const auto& [file, path] : contents)
        {
            if (cancelled()) return "Export cancelled.";
            juce::FileInputStream input(file);
            if (!input.openedOk()) return "Could not read a file for the portable project ZIP.";
            const auto length = input.getTotalLength();
            const auto modified = static_cast<MZ_TIME_T>(file.getLastModificationTime().toMilliseconds() / 1000);
            struct Reader { juce::FileInputStream& stream; const std::function<bool()>& proceed; } reader {input, continueWriting};
            const auto read = [](void* context, mz_uint64 offset, void* buffer, size_t size) -> size_t {
                auto& source = *static_cast<Reader*>(context);
                const auto position = static_cast<juce::int64>(offset);
                if ((source.proceed && !source.proceed()) ||
                    (position != source.stream.getPosition() && !source.stream.setPosition(position))) return 0;
                return static_cast<size_t>(std::max(0, source.stream.read(buffer, static_cast<int>(size))));
            };
            const auto compression = file.hasFileExtension("flac;mp3;ogg;opus;m4a;aac;zip") ? MZ_NO_COMPRESSION : MZ_BEST_SPEED;
            const auto written = mz_zip_writer_add_read_buf_callback(&archive, path.toRawUTF8(), read, &reader,
                static_cast<mz_uint64>(length), &modified, nullptr, 0,
                static_cast<mz_uint>(compression) | MZ_ZIP_FLAG_WRITE_HEADER_SET_SIZE, nullptr, 0, nullptr, 0);
            if (cancelled()) return "Export cancelled.";
            if (!written || input.getPosition() != length || input.getStatus().failed())
                return "Could not write the portable project ZIP.";
        }
        if (!mz_zip_writer_finalize_archive(&archive)) return "Could not write the portable project ZIP.";
        output->flush();
        if (output->getStatus().failed()) return "Could not write the portable project ZIP.";
    }
    // Match TemporaryFile's bounded retries, rechecking the approved target
    // each time so a retry cannot silently replace another writer's output.
    for (int attempt = 0; attempt < 5; ++attempt)
    {
        if (attempt != 0) juce::Thread::sleep(100);
        if (cancelled()) return "Export cancelled.";
        if (archiveTarget(destination) != expected) return archiveConflict;
        if (publishArchive(temporary.getFile(), destination, expected->exists)) return {};
    }
    return "Could not replace the portable project ZIP.";
}
