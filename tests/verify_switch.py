"""Check the packaged switch, the script in its BA2, and the core item binding."""
from pathlib import Path
from struct import unpack_from
from zlib import crc32
import re
import sys

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "switch"))
import build_records as esm

def require(condition, label):
    if not condition:
        raise ValueError(label)

def hash_name(name):
    return crc32(name, 0xFFFFFFFF) ^ 0xFFFFFFFF

esm.verify(esm.OUTPUT.read_bytes())
esm.test_rejections(esm.build())
data = (root / "Data" / "RealZeroGSwitch - Main.ba2").read_bytes()
magic, version, kind, count, names_at, extra = unpack_from("<4sI4sIQQ", data)
require((magic,version,kind,count,extra) == (b"BTDX",2,b"GNRL",1,1), "expected a single Starfield general entry")
name, ext, folder, flags, pos, packed, size, marker = unpack_from("<I4sIIQIII", data,32)
require(name == hash_name(b"rzg_switchquest") and folder == hash_name(b"scripts") and ext == b"pex\0", "archive path hashes")
require((flags,pos,packed,marker)==(0x100100,68,0,0xBAADF00D) and pos+size==names_at,"uncompressed archive boundaries")
path = b"scripts/rzg_switchquest.pex"
require(data[names_at+2:]==path and unpack_from("<H",data,names_at)[0]==len(path), "script path")
body = data[pos:names_at]
require(body[:8]==bytes.fromhex("dec057fa030c0400"), "Starfield PEX")
def string(i):
    n = unpack_from("<H", body,i)[0]
    end = i+2+n
    require(end<=len(body),"string boundary")
    return body[i+2:end].decode("utf-8"), end
i=16
source,i = string(i)
require(source=="RZG_SwitchQuest.psc", "script identity")
for _ in range(2):
    field,i = string(i)
    require(field=="<SUPPRESSED>", "private build metadata")
count = unpack_from("<H",body,i)[0]
i += 2
strings = set()
for _ in range(count):
    text,i = string(i)
    strings.add(text.casefold())
for symbol in ("RZG_SwitchQuest","Quest","ModeSwitch","Weapon","OnQuestInit","GetPlayer","GetItemCount",
               "AddItem","RegisterForRemoteEvent","OnItemEquipped","::remote_Actor_OnItemEquipped","UnequipItem"):
    require(symbol.casefold() in strings,symbol)
for blocked in ("EquipItem","UnequipAll","UnequipItemSlot","RemoveItem","SetValue","Debug","Trace","Notification"):
    require(blocked.casefold() not in strings,blocked)
code=(root/"switch"/source).read_text(encoding="utf-8")
require(re.findall(r"(?im)^\s*\w+\.UnequipItem\((.*)\)",code)==["ModeSwitch, False, True"], "only release the radio")
require("akBaseObject == ModeSwitch && akSender == Game.GetPlayer()" in code,"actor and item identity")
require("pilot.GetItemCount(ModeSwitch) == 0" in code and "pilot.AddItem(ModeSwitch, 1, True)" in code,"grant once")
native=(root/"src"/"plugin.cpp").read_text(encoding="utf-8")
require('"RZG_ZeroGSwitch"' in native and b'RZG_ZeroGSwitch\0' in esm.OUTPUT.read_bytes(),"matching editor ID")
require("0xFE000800u" in (root/"src"/"switch_item.hpp").read_text(encoding="utf-8") and esm.SWITCH==0x01000800,"small-master item number")
print("Verified switch records, inventory slot, model, script path and hashes, compiled calls, grant, player and item binding.")
