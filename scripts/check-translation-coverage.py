"""Check bundled translation coverage against source lookups and indirect UI text."""

import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parent.parent
INVENTORY = Path(__file__).with_name("translation-keys.json")
LANGUAGES = ("de", "es", "fr", "it", "uk")
LITERAL = r'"(?:[^"\\]|\\.)*"'
LOOKUP = re.compile(
    rf"\b(?:tr|trf|menuCaption)\(\s*({LITERAL})\s*[,)]"
    rf"|\bsetUiTooltip\([^,\n]+,\s*({LITERAL})\s*\)"
    rf"|\bFileChooser>\(\s*tr\(\s*({LITERAL})\s*\)"
)


def required_keys():
    inventory = json.loads(INVENTORY.read_text(encoding="utf-8"))
    allowed_fallbacks = set(inventory["allowFallback"])
    keys = dict.fromkeys(inventory["required"], INVENTORY.name)
    # Literal actions in DawMenu are translated indirectly. Include the track
    # popups as well as direct tr() lookups. Menu captions can reuse a dialog
    # key with different case and add the ellipsis at display time.
    track_menu = "Source/Daw/Editor/TrackMenu.cpp"
    for caption in re.findall(r'\.add(?:Item\(\w+, |SubMenu\()"([^"]+)"', (ROOT / track_menu).read_text(encoding="utf-8")):
        if not caption.endswith("..."):
            keys[caption] = track_menu
    for path in sorted((ROOT / "Source").rglob("*")):
        if path.suffix not in (".cpp", ".h") or "Tests" in path.parts or path.stem.endswith(("Test", "Tests")):
            continue
        if path.name == "UiLanguage.cpp":
            # This implementation contains synthetic lookups used to verify fallback.
            continue
        text = path.read_text(encoding="utf-8-sig")
        for match in LOOKUP.finditer(text):
            literal = next(group for group in match.groups() if group is not None)
            try:
                key = json.loads(literal)
            except json.JSONDecodeError:
                # C++ numeric byte escapes are not JSON. They are not literal translation keys.
                continue
            keys[key] = path.relative_to(ROOT).as_posix()
    return {key: source for key, source in keys.items() if key not in allowed_fallbacks}


def check():
    keys = required_keys()
    problems = []
    for language in LANGUAGES:
        path = ROOT / "languages" / f"{language}.json"
        values = json.loads(path.read_text(encoding="utf-8"))
        for key, source in sorted(keys.items()):
            translated = values.get(key)
            if not isinstance(translated, str) or not translated.strip():
                problems.append(f"{path.name}: missing {key!r} ({source})")
            elif set(re.findall(r"{(\d+)}", key)) != set(re.findall(r"{(\d+)}", translated)):
                problems.append(f"{path.name}: invalid placeholders for {key!r} ({source})")
    if problems:
        print("\n".join(problems), file=sys.stderr)
        return 1
    print(f"Checked {len(keys)} source and inventory lookups across {len(LANGUAGES)} language packs.")
    return 0


if __name__ == "__main__":
    sys.exit(check())
