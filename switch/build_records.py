"""Build or verify the three-record RealZeroGSwitch.esm small master.

Run with Python 3.9+ from any folder. No game files or third-party modules
are needed. --verify reads the packaged plugin without writing to disk.
"""

import argparse
from pathlib import Path
from struct import Struct, pack, unpack


OUTPUT = Path(__file__).resolve().parents[1] / "Data" / "RealZeroGSwitch.esm"
RECORD = Struct("<4sIIIIHH")
GROUP = Struct("<4sI4sIII")
FIELD = Struct("<4sH")
VERSION = 0x245
# File-local IDs following the one full master. No runtime load order is assumed.
SWITCH, PREVIEW, QUEST = 0x01000800, 0x01000801, 0x01000802
ICON, OTHER, MISC_SMALL = 0x00174B06, 0x0004334F, 0x0011A47A
MODEL = r"SetDressing\Device01\Device01.nif"
LABEL = "Zero-G Mode Switch"
DESCRIPTION = "Equip to switch between free rotation and strafing at your current angle in zero gravity."


def field(name, data=b""):
    if isinstance(data, str):
        data = data.encode("ascii") + b"\0"
    elif isinstance(data, int):
        data = pack("<I", data)
    return FIELD.pack(name, len(data)) + data


def record(kind, form, flags, fields):
    body = b"".join(field(*item) for item in fields)
    return RECORD.pack(kind, len(body), flags, form, 0, VERSION, 0) + body


def group(kind, form, flags, fields):
    entry = record(kind, form, flags, fields)
    return GROUP.pack(b"GRUP", GROUP.size + len(entry), kind, 0, 0, 0) + entry


def weapon_fields():
    # The base game's Device01 object bounds in meters. The model stays in
    # Starfield's own archives. Both inventory views use our own TRNS.
    bounds = pack("<6f", -0.0512084961, -0.29296875, -0.000030517578125,
                  0.08837890625, 0.112121582, 0.03607177734)
    return [
        (b"EDID", "RZG_ZeroGSwitch"),
        (b"OBND", bounds), (b"ODTY", 0),
        (b"PTT2", pack("<8I", ICON, 0, 0, 0, PREVIEW, PREVIEW, 0, 0)),
        (b"FULL", LABEL), (b"MODL", MODEL), (b"FLLD", 1),
        # OTHER keeps the switch out of the gun and grenade slots.
        (b"ETYP", OTHER), (b"KSIZ", 1), (b"KWDA", MISC_SMALL),
        (b"DESC", DESCRIPTION), (b"STOP",), (b"NNAM", 0),
        # Creation Kit utility-weapon defaults. No ammo, projectiles,
        # damage, monetary value, weight or weapon scripts.
        (b"WAIM", pack("<f31x", 0.25)), (b"WAM2", pack("<20xBBB", 1, 0, 1)),
        (b"WAUD", pack("<280xII", 3, 3)),
        (b"WTUR", pack("<x7f", -180, 180, -90, 90, 180, 180, 1)),
        (b"WCHG", bytes(14)),
        (b"WDMG", pack("<4x4f4xI6x7f", 5, 20, 0.5, 2, 1, *([1] * 7))),
        (b"WFIR", pack("<3xf23xfxf6x", 0.3, 0.33, 0.33)),
        (b"WFLG", pack("<III", 256, 65536, 0)),
        (b"WGEN", pack("<IfIffI", 0, 0, 0, 1, 20, 0)),
        (b"WMEL", pack("<B4xfI", 2, 1, 2)), (b"QNAM", pack("<28xf4x", 1)),
        (b"WRLO", pack("<4xf2x", 1)), (b"WVAR", bytes(49)),
        (b"FLLD", 1), (b"WVIS", pack("<16xI4x", 0x7F7FFFFF)),
        (b"WTRM", pack("<fx3f", 20, 0.3, 0.5, 30)),
    ]


def build():
    # HEDR counts three top-level groups and three records. No CELL edits.
    header = record(b"TES4", 0, 0x101, [
        (b"HEDR", pack("<fII", 0.96, 6, 0x01000800)), (b"CNAM", "N3R3V4R"),
        (b"MAST", "Starfield.esm"), (b"BNAM", "Main"), (b"INCC", 0),
    ])
    preview = group(b"TRNS", PREVIEW, 0x30000, [
        (b"EDID", "RZG_ZeroGSwitchInventory"),
        # Inventory orientation from the author's Device01 helmet switch.
        (b"DATA", pack("<9f", 0, 0, 0, -1.528615236, -0.13747786, -2.827496052, 1, -1, 1)),
        (b"BNAM", b"\0"), (b"ENAM", 0),
    ])
    weapon = group(b"WEAP", SWITCH, 0, weapon_fields())
    # VMAD v6 object format 2. One quest script, one direct weapon property.
    script, prop = b"RZG_SwitchQuest", b"ModeSwitch"
    vmad = (pack("<4H", 6, 2, 1, len(script)) + script +
            pack("<BHH", 0, 1, len(prop)) + prop +
            pack("<BBHhI", 1, 1, 0, -1, SWITCH))
    quest = group(b"QUST", QUEST, 0, [
        (b"EDID", "RZG_SwitchQuest"), (b"VMAD", vmad),
        (b"DNAM", pack("<H10x", 0x111)), (b"NEXT",), (b"ANAM", 0),
    ])
    return header + preview + weapon + quest


def require(condition, detail):
    if not condition:
        raise ValueError(detail)


def verify(data):
    """Independently walk group and field boundaries, then check key contracts."""
    pos = 0
    parsed = {}
    for kind, form, flags in [(b"TES4", 0, 0x101), (b"TRNS", 0x01000801, 0x30000),
                              (b"WEAP", 0x01000800, 0), (b"QUST", 0x01000802, 0)]:
        if kind != b"TES4":
            require(pos + 24 <= len(data), "missing group")
            sig, length, label, level, stamp, extra = GROUP.unpack_from(data, pos)
            require((sig, label, level, stamp, extra) == (b"GRUP", kind, 0, 0, 0), "unexpected group")
            end = pos + length
            pos += 24
        require(pos + 24 <= len(data), "truncated record")
        sig, size, bits, fid, stamp, version, extra = RECORD.unpack_from(data, pos)
        require((sig, bits, fid, stamp, version, extra) == (kind, flags, form, 0, 0x245, 0),
                "record ID, flags or version changed")
        pos += 24
        if kind == b"TES4":
            end = pos + size
        require(pos + size == end <= len(data), "record exceeds group or file")
        fields = {}
        while pos < end:
            require(pos + 6 <= end, "truncated field")
            key, n = FIELD.unpack_from(data, pos)
            pos += 6
            require(pos + n <= end, "field exceeds record")
            require(key not in fields or (kind, key) == (b"WEAP", b"FLLD"), "duplicate field")
            fields[key] = data[pos:pos+n]
            pos += n
        parsed[kind] = fields
    require(pos == len(data), "trailing record or override")
    header, preview, weapon, quest = parsed.values()
    require(header[b"MAST"] == b"Starfield.esm\0" and header[b"HEDR"] == pack("<fII", 0.96, 6, 0x01000800),
            "unexpected master or record count")
    require(len(preview[b"DATA"]) == 36 and
            unpack("<8I", weapon[b"PTT2"]) == (0x174B06, 0, 0, 0, 0x01000801, 0x01000801, 0, 0),
            "inventory transform mismatch")
    require(weapon[b"MODL"] == b"SetDressing\\Device01\\Device01.nif\0" and
            weapon[b"FULL"] == b"Zero-G Mode Switch\0", "unexpected device")
    require(weapon[b"ETYP"] == pack("<I", 0x4334F) and b"VMAD" not in weapon,
            "must use the OTHER slot and a quest listener")
    require(unpack("<IfIffI", weapon[b"WGEN"])[1:3] == (0.0, 0) and weapon[b"WDMG"][:4] == bytes(4),
            "nonzero weight, price or base damage")
    require(quest[b"DNAM"] == b"\x11\x01" + bytes(10), "inactive quest")
    require(quest[b"VMAD"] == (b"\x06\0\x02\0\x01\0\x0f\0RZG_SwitchQuest\0\x01\0"
                               b"\x0a\0ModeSwitch\x01\x01\0\0\xff\xff\0\x08\0\x01"),
            "quest script or weapon binding mismatch")
    require(data == build(), "packaged records differ from source")


def test_rejections(data):
    for bad in (data[:-1], data + b"JUNK",
                data.replace(b"Starfield.esm", b"Different.esm"),
                data.replace(b"ETYP\x04\0\x4f\x33\x04\0", b"ETYP\x04\0\x42\x3f\x01\0"),
                data.replace(b"ModeSwitch", b"WrongField")):
        try:
            verify(bad)
        except ValueError:
            continue
        raise ValueError("invalid switch plugin accepted")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--verify", action="store_true", help="only check the packaged ESM")
    args = parser.parse_args()
    plugin = build()
    verify(plugin)
    test_rejections(plugin)
    if not args.verify:
        OUTPUT.parent.mkdir(parents=True, exist_ok=True)
        OUTPUT.write_bytes(plugin)
    verify(OUTPUT.read_bytes())
    print(f"{OUTPUT.name} verified ({len(plugin)} bytes, 3 new records, 5 rejection tests).")
