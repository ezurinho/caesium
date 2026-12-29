#!/usr/bin/env python3
"""Build src/common/roblox_api_data.cpp from a Roblox API dump.

Usage:
    python scripts/gen-api-data.py API-Dump.json src/common/roblox_api_data.cpp

The dump is the public Roblox API-Dump.json, for example:
https://github.com/MaximumADHD/Roblox-Client-Tracker/blob/roblox/API-Dump.json

Only script data is kept: not-scriptable members are dropped and callbacks are
skipped. Deprecated members go in their own `#deprecated` section and hidden
members (real scriptable properties such as BasePart.Position and
TextLabel.Font) in `#hidden`, so the linter accepts them and warns about the
deprecated ones while completion keeps listing only the current public API.
Read-only members go in `#readonly` (the linter flags writes to them) and
deprecated enum items in `#deprecated_enums`. Services are classes tagged
Service; creatable classes are the classes Instance.new accepts.
"""

import json
import sys
from pathlib import Path

CHUNK_LIMIT = 12000


def clean(text: str) -> str:
    return str(text).replace("|", "/").replace("\r", " ").replace("\n", " ").strip()


def type_name(value) -> str:
    if isinstance(value, list):
        return "(" + ", ".join(type_name(item) for item in value) + ")"
    if not isinstance(value, dict):
        return "?"
    category = value.get("Category", "")
    name = value.get("Name", "?")
    if category == "Enum":
        return "Enum." + name
    return str(name)


def params_text(member) -> str:
    parts = []
    for param in member.get("Parameters", []) or []:
        piece = str(param.get("Name", "value"))
        if "Default" in param:
            piece += "?"
        parts.append(piece)
    return ", ".join(parts)


def member_detail(member) -> str:
    kind = member.get("MemberType")
    if kind == "Function":
        text = "(" + params_text(member) + ")"
        ret = member.get("ReturnType")
        if ret and type_name(ret) not in ("null", "?"):
            text += " -> " + type_name(ret)
        return text
    if kind == "Event":
        params = params_text(member)
        return "(" + params + ")" if params else "event"
    if kind == "Property":
        return type_name(member.get("ValueType"))
    return ""


def build(dump: dict):
    classes = dump["Classes"]
    class_lines = []
    member_lines = []
    deprecated_lines = []
    hidden_lines = []
    readonly_lines = []
    for cls in sorted(classes, key=lambda item: item["Name"]):
        tags = set(cls.get("Tags") or [])
        flags = ""
        is_service = "Service" in tags and not (
            tags & {"NotBrowsable", "Deprecated", "Hidden"}
        )
        is_creatable = not (
            tags
            & {"NotCreatable", "Service", "NotBrowsable", "Deprecated", "Hidden"}
        )
        if is_service:
            flags += "s"
        if is_creatable:
            flags += "c"
        class_lines.append(
            "|".join(
                [
                    clean(cls["Name"]),
                    clean(cls.get("Superclass") or ""),
                    flags,
                ]
            )
        )
        for member in sorted(cls.get("Members", []), key=lambda item: item["Name"]):
            tags = set(member.get("Tags") or [])
            if "NotScriptable" in tags:
                continue
            kind = member.get("MemberType")
            if kind not in ("Function", "Property", "Event"):
                continue
            code = {"Function": "F", "Property": "P", "Event": "E"}[kind]
            line = "|".join(
                [
                    clean(cls["Name"]),
                    clean(member["Name"]),
                    code,
                    clean(member_detail(member)),
                ]
            )
            if "Deprecated" in tags:
                deprecated_lines.append(line)
            elif "Hidden" in tags:
                hidden_lines.append(line)
            else:
                member_lines.append(line)
            if "ReadOnly" in tags:
                readonly_lines.append(clean(cls["Name"]) + "|" + clean(member["Name"]))
    enum_lines = []
    deprecated_enum_lines = []
    for enum in sorted(dump["Enums"], key=lambda item: item["Name"]):
        items = [clean(item["Name"]) for item in enum.get("Items", [])]
        enum_lines.append(clean(enum["Name"]) + "|" + ",".join(items))
        deprecated_items = [
            clean(item["Name"])
            for item in enum.get("Items", [])
            if "Deprecated" in (item.get("Tags") or [])
        ]
        if deprecated_items:
            deprecated_enum_lines.append(
                clean(enum["Name"]) + "|" + ",".join(deprecated_items)
            )
    return (
        class_lines,
        member_lines,
        enum_lines,
        deprecated_lines,
        hidden_lines,
        readonly_lines,
        deprecated_enum_lines,
    )


def chunks_from(lines):
    chunks = []
    current = []
    size = 0
    for line in lines:
        if current and size + len(line) + 1 > CHUNK_LIMIT:
            chunks.append("\n".join(current))
            current = []
            size = 0
        current.append(line)
        size += len(line) + 1
    if current:
        chunks.append("\n".join(current))
    return chunks


def main():
    if len(sys.argv) != 3:
        sys.stderr.write(
            "usage: gen-api-data.py API-Dump.json src/common/roblox_api_data.cpp\n"
        )
        return 2
    source = Path(sys.argv[1])
    target = Path(sys.argv[2])
    dump = json.loads(source.read_text(encoding="utf-8"))
    (
        class_lines,
        member_lines,
        enum_lines,
        deprecated_lines,
        hidden_lines,
        readonly_lines,
        deprecated_enum_lines,
    ) = build(dump)
    body = (
        ["#classes"]
        + class_lines
        + ["#members"]
        + member_lines
        + ["#enums"]
        + enum_lines
        + ["#deprecated"]
        + deprecated_lines
        + ["#hidden"]
        + hidden_lines
        + ["#readonly"]
        + readonly_lines
        + ["#deprecated_enums"]
        + deprecated_enum_lines
    )
    chunks = chunks_from(body)
    out = []
    out.append("// Generated by scripts/gen-api-data.py from the Roblox API dump.")
    out.append("// Do not edit by hand. Regenerate when the Roblox API changes.")
    out.append("//")
    out.append("// Source: MaximumADHD/Roblox-Client-Tracker API-Dump.json")
    out.append(
        "// %d classes, %d members, %d enums, %d deprecated members, %d hidden members, "
        "%d read-only members, %d deprecated enum items."
        % (
            len(class_lines),
            len(member_lines),
            len(enum_lines),
            len(deprecated_lines),
            len(hidden_lines),
            len(readonly_lines),
            sum(line.count(",") + 1 for line in deprecated_enum_lines),
        )
    )
    out.append("")
    out.append('#include "common/roblox_api_data.hpp"')
    out.append("")
    out.append("namespace cae::roblox_api::data {")
    out.append("")
    out.append("const char* const kChunks[] = {")
    for chunk in chunks:
        out.append('R"API(' + chunk + '\n)API",')
    out.append("};")
    out.append("")
    out.append("const int kChunkCount = %d;" % len(chunks))
    out.append("")
    out.append("} // namespace cae::roblox_api::data")
    out.append("")
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text("\n".join(out), encoding="utf-8", newline="\n")
    sys.stdout.write(
        "wrote %s: %d classes, %d members, %d enums, %d deprecated members, "
        "%d hidden members, %d read-only members, %d deprecated enum items, "
        "%d chunks\n"
        % (
            target,
            len(class_lines),
            len(member_lines),
            len(enum_lines),
            len(deprecated_lines),
            len(hidden_lines),
            len(readonly_lines),
            sum(line.count(",") + 1 for line in deprecated_enum_lines),
            len(chunks),
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
