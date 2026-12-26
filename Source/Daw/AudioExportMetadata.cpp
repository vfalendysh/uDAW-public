#include "AudioFileFormats.h"
#include <cstring>
#include <limits>

namespace
{
using juce::MemoryOutputStream;
using juce::String;

void writeUtf16(MemoryOutputStream& out, const String& text)
{
    out.writeShort(static_cast<short>(0xfeff));
    for (auto unit = text.toUTF16().getAddress(); *unit != 0; ++unit)
        out.writeShort(static_cast<short>(*unit));
}

juce::MemoryBlock id3Tag(const SongMetadata& metadata)
{
    constexpr std::array frameIds {"TIT2", "TPE1", "TALB", "TYER", "TRCK", "TCON", "TXXX", "COMM"};
    static_assert(frameIds.size() == SongMetadata::fields.size());
    MemoryOutputStream frames;
    for (size_t i = 0; i < frameIds.size(); ++i)
    {
        const auto field = static_cast<SongField>(i);
        const auto& value = metadata[field];
        if (value.isEmpty()) continue;
        MemoryOutputStream frame;
        frame.writeByte(1); // ID3v2.3 UTF-16 with a BOM.
        if (field == SongField::version || field == SongField::comments)
        {
            if (field == SongField::comments) frame.write("eng", 3);
            writeUtf16(frame, field == SongField::version ? "Version" : "");
            frame.writeShort(0);
        }
        writeUtf16(frame, value);
        frames.write(frameIds[i], 4);
        frames.writeIntBigEndian(static_cast<int>(frame.getDataSize()));
        frames.writeShort(0);
        frames.write(frame.getData(), frame.getDataSize());
    }
    if (frames.getDataSize() == 0) return {};
    MemoryOutputStream tag;
    tag.write("ID3\x03\x00\x00", 6);
    const auto bytes = frames.getDataSize();
    for (const auto shift : {21, 14, 7, 0}) tag.writeByte(static_cast<char>((bytes >> shift) & 0x7f));
    tag.write(frames.getData(), bytes);
    return tag.getMemoryBlock();
}

juce::MemoryBlock flacComments(const SongMetadata& metadata)
{
    constexpr std::array names {"TITLE", "ARTIST", "ALBUM", "DATE", "TRACKNUMBER", "GENRE", "VERSION", "COMMENT"};
    static_assert(names.size() == SongMetadata::fields.size());
    juce::StringArray comments;
    for (size_t i = 0; i < names.size(); ++i)
        if (const auto& value = metadata[static_cast<SongField>(i)]; value.isNotEmpty())
            comments.add(String(names[i]) + "=" + value);
    MemoryOutputStream bytes;
    bytes.writeInt(4);
    bytes.write("uDAW", 4);
    bytes.writeInt(comments.size());
    for (const auto& comment : comments)
    {
        const auto length = comment.getNumBytesAsUTF8();
        bytes.writeInt(static_cast<int>(length));
        bytes.write(comment.toRawUTF8(), length);
    }
    return bytes.getMemoryBlock();
}

bool copyBytes(juce::InputStream& in, juce::OutputStream& out, int64_t length, const ExportProgress& progress)
{
    std::array<char, 65536> block;
    while (length > 0)
    {
        if (progress && !progress(0.99, ExportPhase::finishing)) return false;
        const auto n = in.read(block.data(), static_cast<int>(std::min<int64_t>(length, block.size())));
        if (n <= 0 || !out.write(block.data(), static_cast<size_t>(n))) return false;
        length -= n;
    }
    return true;
}

bool replaceTags(const juce::File& file, ExportFormat format, const juce::MemoryBlock& tag, const ExportProgress& progress)
{
    auto in = file.createInputStream();
    juce::TemporaryFile temporary(file);
    auto out = temporary.getFile().createOutputStream();
    if (!in || !out) return false;
    if (format == ExportFormat::mp3)
    {
        std::array<uint8_t, 10> header {};
        if (in->read(header.data(), static_cast<int>(header.size())) != static_cast<int>(header.size())) return false;
        int64_t start = 0;
        if (std::memcmp(header.data(), "ID3", 3) == 0)
        {
            start = 10 + (header[2] == 4 && (header[5] & 0x10) != 0 ? 10 : 0);
            start += (header[6] << 21) + (header[7] << 14) + (header[8] << 7) + header[9];
        }
        if (start >= in->getTotalLength() || !in->setPosition(start) || !out->write(tag.getData(), tag.getSize()))
            return false;
    }
    else
    {
        std::array<uint8_t, 4> header {};
        if (in->read(header.data(), 4) != 4 || std::memcmp(header.data(), "fLaC", 4) != 0 || !out->write(header.data(), 4))
            return false;
        bool last = false;
        while (!last)
        {
            if (in->read(header.data(), 4) != 4) return false;
            last = (header[0] & 0x80) != 0;
            header[0] &= 0x7f;
            const auto length = (header[1] << 16) + (header[2] << 8) + header[3];
            if (length > in->getTotalLength() - in->getPosition()) return false;
            if (header[0] == 4)
            {
                if (!in->setPosition(in->getPosition() + length)) return false;
            }
            else if (!out->write(header.data(), 4) || !copyBytes(*in, *out, length, progress))
                return false;
        }
        const auto length = tag.getSize();
        const std::array<uint8_t, 4> comments {0x84, static_cast<uint8_t>(length >> 16),
                                               static_cast<uint8_t>(length >> 8), static_cast<uint8_t>(length)};
        if (!out->write(comments.data(), comments.size()) || !out->write(tag.getData(), length)) return false;
    }
    if (!copyBytes(*in, *out, in->getTotalLength() - in->getPosition(), progress)) return false;
    out->flush();
    if (out->getStatus().failed()) return false;
    out.reset();
    in.reset();
    return temporary.overwriteTargetFileWithTemporary();
}

bool appendId3Chunk(const juce::File& file, ExportFormat format, const juce::MemoryBlock& tag)
{
    const auto wav = format == ExportFormat::wav;
    auto in = file.createInputStream();
    std::array<char, 16> header {};
    if (!in || in->read(header.data(), static_cast<int>(header.size())) != static_cast<int>(header.size())) return false;
    const auto rf64 = wav && std::memcmp(header.data(), "RF64", 4) == 0 && std::memcmp(header.data() + 12, "ds64", 4) == 0;
    if (!rf64 && std::memcmp(header.data(), wav ? "RIFF" : "FORM", 4) != 0) return false;
    const auto end = in->getTotalLength();
    in.reset();
    const auto bytes = static_cast<int64_t>(tag.getSize());
    const auto containerSize = end + bytes + (bytes & 1);
    if (!rf64 && containerSize > std::numeric_limits<uint32_t>::max()) return false;
    auto out = file.createOutputStream();
    if (!out || !out->setPosition(end) || !out->write(wav ? "id3 " : "ID3 ", 4) ||
        !(wav ? out->writeInt(static_cast<int>(bytes)) : out->writeIntBigEndian(static_cast<int>(bytes))) ||
        !out->write(tag.getData(), tag.getSize()) || ((bytes & 1) != 0 && !out->writeByte(0)))
        return false;
    if (!(rf64 ? out->setPosition(20) && out->writeInt64(containerSize)
               : out->setPosition(4) && (wav ? out->writeInt(static_cast<int>(containerSize))
                                             : out->writeIntBigEndian(static_cast<int>(containerSize)))))
        return false;
    out->flush();
    return out->getStatus().wasOk();
}
}

const char* AudioFileFormats::exportExtension(ExportFormat format)
{
    switch (format)
    {
        case ExportFormat::wav: return ".wav";
        case ExportFormat::flac: return ".flac";
        case ExportFormat::mp3: return ".mp3";
        case ExportFormat::aiff: return ".aiff";
        case ExportFormat::vorbis: return ".ogg";
    }
    return "";
}

std::unordered_map<String, String> AudioFileFormats::writerMetadata(ExportFormat format, const SongMetadata& metadata)
{
    std::unordered_map<String, String> tags;
    const auto add = [&](const char* key, SongField field) {
        if (const auto& value = metadata[field]; value.isNotEmpty()) tags.emplace(key, value);
    };
    using Wav = juce::WavAudioFormat;
    if (format == ExportFormat::wav)
    {
        add(Wav::riffInfoTitle, SongField::title);
        add(Wav::riffInfoArtist, SongField::artist);
        add(Wav::riffInfoProductName, SongField::album);
        add(Wav::riffInfoDateCreated, SongField::year);
        add(Wav::riffInfoTrackNumber, SongField::track);
        add(Wav::riffInfoGenre, SongField::genre);
        add(Wav::riffInfoComments, SongField::comments);
    }
   #if JUCE_USE_OGGVORBIS
    if (format == ExportFormat::vorbis)
    {
        using Vorbis = juce::OggVorbisAudioFormat;
        add(Vorbis::id3title, SongField::title);
        add(Vorbis::id3artist, SongField::artist);
        add(Vorbis::id3album, SongField::album);
        add(Vorbis::id3date, SongField::year);
        add(Vorbis::id3trackNumber, SongField::track);
        add(Vorbis::id3genre, SongField::genre);
        auto comment = metadata[SongField::comments];
        if (const auto& version = metadata[SongField::version]; version.isNotEmpty())
            comment += (comment.isEmpty() ? String{} : String("\n")) + "Version: " + version;
        if (comment.isNotEmpty()) tags.emplace(Vorbis::id3comment, comment);
    }
   #endif
    return tags;
}

String AudioFileFormats::writeExportMetadata(const juce::File& file, ExportFormat format, const SongMetadata& metadata,
                                             const ExportProgress& progress)
{
    if (metadata == SongMetadata{} || format == ExportFormat::vorbis) return {};
    const auto tag = format == ExportFormat::flac ? flacComments(metadata) : id3Tag(metadata);
    const auto success = format == ExportFormat::wav || format == ExportFormat::aiff
        ? appendId3Chunk(file, format, tag) : replaceTags(file, format, tag, progress);
    if (success) return {};
    return progress && !progress(0.99, ExportPhase::finishing) ? "Export cancelled." : "Could not write the export metadata.";
}
