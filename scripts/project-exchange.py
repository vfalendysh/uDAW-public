"""Translate editable audio timelines between uDAW and standard project files."""

import json
import math
import os
from pathlib import Path
import shutil
import sys
import tempfile
from urllib.parse import quote, unquote, urlsplit
import wave
import xml.etree.ElementTree as ET

PAGE = 1024 * 1024
MAX_MANIFEST = 16 * PAGE
MAX_AUDIO = 1024 * PAGE
MAX_CLIPS = 4096
MAX_TRACKS = 64
SUPER_CLOCK = 282240000


def load_json(path):
    if path.stat().st_size > MAX_MANIFEST:
        raise ValueError("The timeline file is too large.")
    return json.loads(path.read_text(encoding="utf-8-sig"))


def local_path(folder, value, *, uri=False):
    value = str(value)
    if not value:
        raise ValueError("A clip has no media reference.")
    if value.startswith("file:"):
        locator = urlsplit(value)
        if locator.netloc not in ("", "localhost"):
            raise ValueError("Network media references are unsupported.")
        value = unquote(locator.path)
        if os.name == "nt" and len(value) > 2 and value[0] == "/" and value[2] == ":":
            value = value[1:]
    elif "://" in value:
        raise ValueError("Remote media references are unsupported.")
    elif uri:
        value = unquote(value)
    if value.startswith(("//", "\\\\")):
        raise ValueError("Network media references are unsupported.")
    return (folder / value).resolve()


def clip_row(path, name, position, start, duration, muted=False, gain=1):
    return dict(path=str(path), name=name, position=position, start=start, duration=duration,
                muted=muted, gain=gain)


def schema(type_name, **props):
    return {"OTIO_SCHEMA": type_name, **props}


def schema_name(item):
    return item.get("OTIO_SCHEMA", "").split(".")[0]


def item_range(start, duration, rate):
    def time(seconds):
        return schema("RationalTime.1", value=seconds * rate, rate=rate)
    return schema("TimeRange.1", start_time=time(start), duration=time(duration))


def parse_range(span):
    def seconds(time):
        rate, value = float(time["rate"]), float(time["value"])
        if not math.isfinite(rate) or not math.isfinite(value) or rate <= 0:
            raise ValueError("An OpenTimelineIO time value is invalid.")
        return value / rate
    return seconds(span["start_time"]), seconds(span["duration"])


def otio_reference(item):
    reference = item.get("media_reference")
    return reference if reference is not None else item["media_references"][item["active_media_reference_key"]]


def import_otio(source, workspace):
    timeline = load_json(source)
    if schema_name(timeline) != "Timeline":
        raise ValueError("Expected an OpenTimelineIO Timeline.")
    rows = []
    warnings = set()
    stack = timeline["tracks"]
    if schema_name(stack) != "Stack":
        raise ValueError("Expected an OpenTimelineIO track stack.")
    stack_range = stack.get("source_range")
    trim_start, trim_end = 0, math.inf
    if stack_range is not None:
        trim_start, trim_length = parse_range(stack_range)
        trim_end = trim_start + trim_length
        if trim_start < 0 or trim_length < 0 or not math.isfinite(trim_end):
            raise ValueError("The OpenTimelineIO track stack has an invalid trim range.")
    stack_enabled = stack.get("enabled", True)
    for track in stack["children"]:
        if schema_name(track) != "Track" or track.get("kind") != "Audio":
            warnings.add("Video tracks and nested timeline stacks were left out.")
            continue
        if track.get("source_range") or not track.get("enabled", True):
            raise ValueError("Trimmed or disabled OpenTimelineIO tracks are not supported.")
        row = dict(name=track.get("name", ""), clips=[])
        position = 0
        for item in track["children"]:
            kind = schema_name(item)
            if kind == "Transition":
                warnings.add("OpenTimelineIO transitions were left out.")
                continue
            if kind == "Gap":
                position += parse_range(item["source_range"])[1]
                continue
            if kind != "Clip":
                raise ValueError("This OpenTimelineIO audio track uses an unsupported nested item.")
            # A stack trim can discard offline media. Only resolve a reference
            # before intersection when it supplies the clip's duration.
            start, length = parse_range(item.get("source_range") or otio_reference(item)["available_range"])
            if length <= 0 or not math.isfinite(position + length):
                raise ValueError("An OpenTimelineIO clip has an invalid duration.")
            end = position + length
            clip_start, clip_end = max(position, trim_start), min(end, trim_end)
            source_start = start + (clip_start - position)
            position = end
            if clip_end <= clip_start:
                continue
            reference = otio_reference(item)
            if schema_name(reference) != "ExternalReference":
                raise ValueError("An OpenTimelineIO clip has no external audio file.")
            if reference.get("available_range"):
                source_start -= parse_range(reference["available_range"])[0]
            if item.get("effects"):
                warnings.add("OpenTimelineIO clip effects were left out.")
            media = local_path(source.parent, reference["target_url"], uri=True)
            muted = not stack_enabled or not item.get("enabled", True)
            row["clips"].append(clip_row(media, item.get("name", ""), clip_start - trim_start,
                                         source_start, clip_end - clip_start, muted))
        rows.append(row)
    return dict(title=timeline.get("name", source.stem), rate=48000, tracks=rows, warnings=sorted(warnings))


def non_overlapping(rows):
    for row in rows:
        layers = [[]]
        end_times = [0]
        for clip in sorted(row["clips"], key=lambda item: item["position"]):
            for index, end in enumerate(end_times):
                if clip["position"] >= end - 1e-7:
                    break
            else:
                index = len(layers)
                layers.append([])
                end_times.append(0)
            layers[index].append(clip)
            end_times[index] = clip["position"] + clip["duration"]
        for index, clips in enumerate(layers):
            yield dict(name=row["name"] if index == 0 else f'{row["name"]} ({index + 1})', clips=clips)


def export_otio(timeline, destination, asset_dir):
    copies = {}
    rows = []
    for row in timeline["tracks"]:
        position = 0
        children = []
        for clip in row["clips"]:
            if clip["position"] - position > 1e-7:
                children.append(schema("Gap.1", name="", metadata={}, effects=[], markers=[],
                                       source_range=item_range(0, clip["position"] - position, timeline["rate"])))
            media = Path(clip["path"])
            if media not in copies:
                target = asset_dir / media.name
                shutil.copyfile(media, target)
                copies[media] = quote(target.relative_to(destination.parent).as_posix())
            rate = clip["mediaRate"]
            reference = schema("ExternalReference.1", name=media.stem, metadata={}, target_url=copies[media],
                               available_range=item_range(0, clip["mediaLength"], rate))
            children.append(schema("Clip.2", name=clip["name"], metadata={}, effects=[], markers=[],
                                   source_range=item_range(clip["start"], clip["duration"], rate),
                                   enabled=not clip["muted"], media_references={"DEFAULT_MEDIA": reference},
                                   active_media_reference_key="DEFAULT_MEDIA"))
            position = clip["position"] + clip["duration"]
        rows.append(schema("Track.1", name=row["name"], kind="Audio", metadata={}, effects=[], markers=[],
                           source_range=None, children=children))
    stack = schema("Stack.1", name="tracks", metadata={}, effects=[], markers=[], source_range=None, children=rows)
    return schema("Timeline.1", name=timeline["title"], metadata={}, global_start_time=None, tracks=stack)


def ardour_time(value, rate, clock):
    value = value.split("@", 1)[0]
    if value.startswith("a"):
        return int(value[1:]) / clock
    if value.startswith("b"):
        raise ValueError("This Ardour session uses beat-locked audio regions. Convert them to audio time first.")
    return int(value) / rate


def import_ardour(source, workspace):
    if source.stat().st_size > MAX_MANIFEST:
        raise ValueError("The Ardour session file is too large.")
    session = ET.parse(source).getroot()
    if session.tag != "Session":
        raise ValueError("Expected an Ardour Session file.")
    rate = int(session.get("sample-rate", session.get("nominal-sample-rate", "48000")))
    tempo_map = session.find("TempoMap")
    default_clock = tempo_map.get("superclocks-per-second", SUPER_CLOCK) if tempo_map is not None else SUPER_CLOCK
    clock = int(session.get("superclock-ticks-per-second", default_clock))
    if rate <= 0 or clock <= 0:
        raise ValueError("The Ardour session rate is invalid.")
    audio_folders = list((source.parent / "interchange").glob("*/audiofiles"))
    audio_folders.extend([source.parent / "audiofiles", source.parent / "sounds", source.parent])
    sources = {item.attrib["id"]: item for item in session.findall("Sources/Source") if item.get("type") == "audio"}
    rows = []
    warnings = set()
    playlists = {playlist.get("id"): playlist for playlist in session.findall("Playlists/Playlist")}
    for route in session.findall("Routes/Route"):
        active = route.get("audio-playlist")
        if not active:
            continue
        if active not in playlists:
            raise ValueError("An Ardour track has no active audio playlist.")
        row = dict(name=route.get("name", ""), clips=[])
        for region in playlists[active].findall("Region"):
            count = int(region.get("channels", "1"))
            if count not in (1, 2):
                raise ValueError("This Ardour region is wider than stereo.")
            media = [sources[region.attrib[f"source-{i}"]] for i in range(count)]
            channel_map = [int(item.get("channel", "0")) for item in media]
            paths = []
            for item in media:
                name = item.attrib["name"]
                paths.append(next((path for folder in audio_folders if (path := local_path(folder, name)).is_file()),
                                  local_path(source.parent, name)))
            if len(set(paths)) != 1:
                raise ValueError("This Ardour region uses split stereo files. Bounce it to interleaved stereo first.")
            length, _, embedded_position = region.attrib["length"].partition("@")
            position = region.get("position", embedded_position)
            if not position:
                raise ValueError("An Ardour region is missing its timeline position.")
            clip = clip_row(paths[0], region.get("name", ""), ardour_time(position, rate, clock),
                            ardour_time(region.attrib["start"], rate, clock), ardour_time(length, rate, clock),
                            region.get("muted") in ("1", "yes", "true"), float(region.get("scale-amplitude", "1")))
            clip["channelMap"] = channel_map
            row["clips"].append(clip)
            if region.find("FadeIn") is not None or region.find("FadeOut") is not None:
                warnings.add("Ardour region fades were left out.")
        rows.append(row)
    return dict(title=session.get("name", source.stem), rate=rate, tracks=rows, warnings=sorted(warnings))


def export_ardour(timeline, destination, audio_dir, created_media):
    counter = iter(range(1, 1_000_000))
    def ident():
        return str(next(counter))
    def audio_time(seconds):
        return f"a{round(seconds * SUPER_CLOCK)}"
    session = ET.Element("Session", {"version": "7000", "name": destination.stem,
        "sample-rate": str(timeline["rate"]), "superclock-ticks-per-second": str(SUPER_CLOCK)})
    origin = {"sclock": "0", "quarters": "0:0", "bbt": "1|1|0"}
    tempo_map = ET.SubElement(session, "TempoMap", {"superclocks-per-second": str(SUPER_CLOCK), "time-domain": "AudioTime"})
    tempos = ET.SubElement(tempo_map, "Tempos")
    ET.SubElement(tempos, "Tempo", {**origin, "npm": "120", "enpm": "120", "note-type": "4",
                                   "type": "Constant", "locked-to-meter": "1", "continuing": "0", "active": "1"})
    meters = ET.SubElement(tempo_map, "Meters")
    ET.SubElement(meters, "Meter", {**origin, "note-value": "4", "divisions-per-bar": "4"})
    ET.SubElement(tempo_map, "MusicTimes")
    config = ET.SubElement(session, "Config")
    ET.SubElement(config, "Option", name="native-file-data-format", value="FormatFloat")
    for section in ("Metadata", "RouteGroups", "Bundles"):
        ET.SubElement(session, section)
    locations = ET.SubElement(session, "Locations")
    end = max(clip["position"] + clip["duration"] for row in timeline["tracks"] for clip in row["clips"])
    ET.SubElement(locations, "Location", id=ident(), name="session", start="a0", end=audio_time(end),
                  flags="IsSessionRange", locked="0")
    sources = ET.SubElement(session, "Sources")
    routes = ET.SubElement(session, "Routes")
    playlists = ET.SubElement(session, "Playlists")
    ET.SubElement(session, "Regions")
    files = {}
    def route(name, flags, order, playlist=None):
        props = {"id": ident(), "name": name, "default-type": "audio", "active": "1",
                 "denormal-protection": "0"}
        if playlist is not None:
            props["audio-playlist"] = playlist
        element = ET.SubElement(routes, "Route", props)
        ET.SubElement(element, "PresentationInfo", {"order": str(order), "flags": flags})
        for direction in ("Input", "Output"):
            io = ET.SubElement(element, "IO", {"name": name, "id": ident(), "direction": direction,
                                               "default-type": "audio"})
            for channel in range(1, 3):
                suffix = "in" if direction == "Input" else "out"
                port = ET.SubElement(io, "Port", {"type": "audio", "name": f"{name}/audio_{suffix} {channel}"})
                if direction == "Output" and playlist is not None:
                    ET.SubElement(port, "Connection", {"other": f"Master/audio_in {channel}"})
        return element
    route("Master", "MasterOut", 0)
    route_names = {"Master"}
    for index, row in enumerate(timeline["tracks"], 1):
        playlist_id = ident()
        route_name = row["name"] if row["name"] != "Master" else "Master audio"
        base, suffix = route_name, index
        while route_name in route_names:
            route_name = f"{base} ({suffix})"
            suffix += 1
        route_names.add(route_name)
        audio_track = route(route_name, "AudioTrack", index, playlist_id)
        playlist = ET.SubElement(playlists, "Playlist", id=playlist_id, name=route_name,
                                 type="audio", **{"orig-track-id": audio_track.get("id")})
        for clip in row["clips"]:
            path = Path(clip["path"])
            if path not in files:
                descriptor, filename = tempfile.mkstemp(prefix="udaw-", suffix=".wav", dir=audio_dir)
                os.close(descriptor)
                output = Path(filename)
                created_media.append(output)
                shutil.copyfile(path, output)
                basename = output.name
                files[path] = []
                for channel in range(clip["channels"]):
                    id_ = ident()
                    ET.SubElement(sources, "Source", id=id_, name=basename, type="audio", channel=str(channel),
                                  flags="")
                    files[path].append(id_)
            source_ids = files[path]
            attrs = {"name": clip["name"], "id": ident(), "type": "audio", "channels": str(len(source_ids)),
                     "start": audio_time(clip["start"]),
                     "length": audio_time(clip["duration"]) + "@" + audio_time(clip["position"]),
                     "opaque": "0", "muted": "1" if clip["muted"] else "0"}
            for i, id_ in enumerate(source_ids):
                attrs.update({f"source-{i}": id_, f"master-source-{i}": id_})
            ET.SubElement(playlist, "Region", attrs)
    session.set("id-counter", ident())
    return ET.tostring(session, encoding="utf-8", xml_declaration=True)


def aaf_module():
    try:
        import aaf2
    except ImportError as error:
        raise ValueError("AAF project exchange needs the pyaaf2 Python package.") from error
    return aaf2


def export_aaf(timeline, destination):
    aaf2 = aaf_module()
    rate = int(timeline["rate"])
    with aaf2.open(str(destination), "w") as file:
        composition = file.create.CompositionMob(timeline["title"])
        file.content.mobs.append(composition)
        assets = {}
        for row in timeline["tracks"]:
            slot = composition.create_sound_slot(rate)
            slot.name = row["name"]
            sequence = slot.segment
            cursor = 0
            for clip in row["clips"]:
                position = round(clip["position"] * rate)
                length = round((clip["position"] + clip["duration"]) * rate) - position
                if length <= 0:
                    if not clip["muted"]:
                        raise ValueError("An unmuted audio clip rounds to less than one frame on the AAF edit grid.")
                    continue
                if not clip["muted"]:
                    path = clip["path"]
                    if path not in assets:
                        master = file.create.MasterMob(clip["name"])
                        file.content.mobs.append(master)
                        source_slot = master.import_audio_essence(path)
                        assets[path] = (master, int(source_slot.edit_rate), int(source_slot.segment.length))
                    master, media_rate, media_frames = assets[path]
                    start = round(clip["start"] * media_rate)
                    # The source reference is in native frames. Only the composition uses the edit grid.
                    length = min(length, (media_frames - start) * rate // media_rate)
                    if length <= 0:
                        raise ValueError("An AAF clip is shorter than the remaining media on its edit grid.")
                if position > cursor:
                    sequence.components.append(file.create.Filler("sound", position - cursor))
                if clip["muted"]:
                    sequence.components.append(file.create.Filler("sound", length))
                else:
                    sequence.components.append(master.create_source_clip(1, start, length))
                cursor = position + length
            sequence.length = cursor


def import_aaf(source, workspace):
    aaf2 = aaf_module()
    rows = []
    warnings = set()
    extracted = {}
    remaining_decoded_audio = 4 * MAX_AUDIO
    with aaf2.open(str(source), "r") as file:
        compositions = list(file.content.toplevel()) or list(file.content.compositionmobs())
        if not compositions:
            raise ValueError("The AAF file has no composition.")
        if len(compositions) > 1:
            warnings.add("Only the first AAF composition was imported.")
        composition = compositions[0]
        for slot in composition.slots:
            segment = slot.segment
            if str(segment.media_kind).lower() != "sound":
                continue
            row = dict(name=slot.name or "", clips=[])
            edit_rate = float(slot.edit_rate)
            if edit_rate <= 0:
                raise ValueError("An AAF audio track has an invalid edit rate.")
            cursor = -int(slot.origin or 0)
            for item in getattr(segment, "components", [segment]):
                length = int(item.length)
                if isinstance(item, aaf2.components.SourceClip):
                    target, target_slot = item.mob, item.slot
                    if target_slot is None:
                        raise ValueError("An AAF clip does not identify a source slot.")
                    start = int(item.start) / float(target_slot.edit_rate)
                    name = target.name if target else ""
                    for _ in range(32):
                        reference = target_slot.segment if target_slot else None
                        if not isinstance(reference, aaf2.components.SourceClip) or reference.mob is None:
                            break
                        target, target_slot = reference.mob, reference.slot
                        if target_slot is None:
                            raise ValueError("An AAF clip has a broken source chain.")
                        start += int(reference.start) / float(target_slot.edit_rate)
                    if target is None or not hasattr(target, "descriptor"):
                        raise ValueError("An AAF clip has an unresolved audio reference.")
                    descriptor = target.descriptor
                    key = str(target.mob_id)
                    if key not in extracted:
                        data = file.content.essencedata.get(target.mob_id)
                        if data is None:
                            for location in descriptor["Locator"].value or []:
                                path = local_path(source.parent, location["URLString"].value)
                                if path.is_file():
                                    extracted[key] = path
                                    break
                            else:
                                raise ValueError("An AAF clip's linked audio could not be found.")
                        else:
                            if not isinstance(descriptor, aaf2.essence.PCMDescriptor):
                                raise ValueError("Only embedded PCM audio is supported in AAF projects.")
                            depth = int(descriptor["QuantizationBits"].value)
                            channels = int(descriptor["Channels"].value)
                            count = int(descriptor.length)
                            byte_count = count * channels * (depth // 8)
                            decoded_bytes = count * channels * 4
                            sample_rate = round(float(descriptor["AudioSamplingRate"].value))
                            if (depth not in (16, 24, 32) or channels not in (1, 2) or not 8000 <= sample_rate <= 384000
                                    or not 0 < byte_count <= MAX_AUDIO):
                                raise ValueError("An AAF audio asset exceeds the supported PCM limits.")
                            if decoded_bytes > remaining_decoded_audio:
                                raise ValueError("The embedded AAF audio exceeds the decoded-audio budget.")
                            remaining_decoded_audio -= decoded_bytes
                            path = workspace / f"aaf-audio-{len(extracted)}.wav"
                            stream = data.open("r")
                            with wave.open(str(path), "wb") as audio:
                                audio.setparams((channels, depth // 8, sample_rate, 0, "NONE", ""))
                                remaining = byte_count
                                while remaining > 0:
                                    chunk = stream.read(min(PAGE, remaining))
                                    if not chunk:
                                        raise ValueError("An embedded AAF audio asset is incomplete.")
                                    audio.writeframesraw(chunk)
                                    remaining -= len(chunk)
                            extracted[key] = path
                    row["clips"].append(clip_row(extracted[key], name, cursor / edit_rate, start, length / edit_rate))
                elif isinstance(item, aaf2.components.Transition):
                    warnings.add("AAF transitions were left out.")
                    cursor -= length
                    continue
                elif not isinstance(item, aaf2.components.Filler):
                    warnings.add("Unsupported AAF audio effects and segments were left out.")
                cursor += length
            rows.append(row)
        return dict(title=composition.name, rate=48000, tracks=rows, warnings=sorted(warnings))


def write_export(kind, timeline, destination, final_destination):
    rows = list(non_overlapping(timeline["tracks"])) if kind in (".aaf", ".otio") else timeline["tracks"]
    if len(rows) > MAX_TRACKS:
        raise ValueError("The export needs more than 64 audio tracks. Reduce overlapping clips or bounce tracks before exporting.")
    if kind == ".aaf":
        assets = {clip["path"] for row in rows for clip in row["clips"] if not clip["muted"]}
        remaining_decoded_audio = 4 * MAX_AUDIO
        for asset in assets:
            with wave.open(str(asset), "rb") as media:
                sample_count = media.getnframes() * media.getnchannels()
                byte_count = sample_count * media.getsampwidth()
            if not 0 < byte_count <= MAX_AUDIO:
                raise ValueError("The AAF export exceeds the embedded audio limit. Bounce or trim source audio before exporting.")
            decoded_bytes = sample_count * 4
            if decoded_bytes > remaining_decoded_audio:
                raise ValueError("The AAF export exceeds the decoded-audio budget. Bounce or trim source audio before exporting.")
            remaining_decoded_audio -= decoded_bytes
    timeline = dict(timeline, tracks=rows)
    sidecar = None
    created_media = []
    try:
        with tempfile.TemporaryDirectory(prefix=".udaw-export-", dir=destination.parent) as stage:
            temporary = Path(stage) / destination.name
            if kind == ".aaf":
                export_aaf(timeline, temporary)
            elif kind == ".otio":
                sidecar = Path(tempfile.mkdtemp(prefix=f"{destination.stem}-audio-", dir=destination.parent))
                data = export_otio(timeline, destination, sidecar)
                temporary.write_text(json.dumps(data, ensure_ascii=False, allow_nan=False), encoding="utf-8")
            else:
                interchange = final_destination.parent / "interchange"
                if interchange.resolve() != final_destination.parent.resolve() / interchange.name:
                    raise ValueError("The Ardour interchange directory redirects to another folder.")
                media_roots = []
                if interchange.is_dir():
                    media_roots = [entry for entry in interchange.iterdir()
                                   if entry.is_dir() and not entry.name.startswith(".")]
                if len(media_roots) > 1:
                    raise ValueError("Ardour requires one media folder inside interchange. Export to a new session folder.")
                media_root = media_roots[0] if media_roots else interchange / final_destination.parent.name
                final_audio = media_root / "audiofiles"
                if final_audio.resolve() != interchange.resolve() / media_root.name / final_audio.name:
                    raise ValueError("The Ardour audio directory redirects to another folder.")
                audio = destination.parent / interchange.name / media_root.name / final_audio.name
                audio.mkdir(parents=True, exist_ok=True)
                temporary.write_bytes(export_ardour(timeline, destination, audio, created_media))
            os.replace(temporary, destination)
    except Exception:
        if sidecar is not None:
            shutil.rmtree(sidecar, ignore_errors=True)
        for media in created_media:
            media.unlink(missing_ok=True)
        raise


def main():
    direction, kind, source, destination, error, *target = sys.argv[1:]
    source, destination, error = Path(source), Path(destination), Path(error)
    final_destination = Path(target[0]) if target else destination
    readers = {".otio": import_otio, ".ardour": import_ardour, ".aaf": import_aaf}
    try:
        if direction == "import":
            manifest = readers[kind](source, destination.parent)
            if sum(len(track["clips"]) for track in manifest["tracks"]) > MAX_CLIPS:
                raise ValueError("The project exchange file exceeds the audio clip limit.")
            destination.write_text(json.dumps(manifest, ensure_ascii=False, allow_nan=False), encoding="utf-8")
        else:
            write_export(kind, load_json(source), destination, final_destination)
    except (ValueError, KeyError, TypeError, ArithmeticError, OSError, RuntimeError, EOFError, wave.Error, ET.ParseError) as failure:
        error.write_text(str(failure)[:2000] or "Could not convert the project file.", encoding="utf-8")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
