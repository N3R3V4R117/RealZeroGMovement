"""Read-only checks against Starfield 1.16.244.0, the local Address Library and the built DLL.
Run with Python 3 and pefile. No running game is required.
"""
from pathlib import Path
import argparse
import hashlib
import json
import re
import struct
import pefile

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("game", nargs="?", type=Path, default=Path(r"C:\Program Files (x86)\Steam\steamapps\common\Starfield"))
game = parser.parse_args().game
exe = pefile.PE(str(game / "Starfield.exe"), fast_load=True)
plugins = game / "Data/SFSE/Plugins"
addresses = (plugins / "versionlib-1-16-244-0.bin").read_bytes()
checks = 0

def require(condition, label):
    global checks
    if not condition:
        raise RuntimeError("Failed: " + label)
    checks += 1

def rva(i):
    return struct.unpack_from("<I", addresses, 96 + 4*i)[0]

def virtual(table, slot):
    ptr = struct.unpack("<Q", exe.get_data(rva(table) + slot * 8, 8))[0]
    return ptr - exe.OPTIONAL_HEADER.ImageBase

require(virtual(433638, 8) == 0x12BE7C0, "TogglePOV handler")
for site, code in {
    0xB97549: "e8f22600004c8bc0488b134885d2741048b90100200000080000f0480fc14a084889542420896c2428897c242c6689742430",
    0x12BE894: "488b464088485a488b4640c6405b01",
    0x12C5780: "4038aeb2000000741ac5fa100517a2cf04c5fa588eac000000c5fa118eac000000eb0689aeac000000",
    0x1E95335: "80b8b2000000007412c5fa100502010c04c5f82f80ac000000720332c0c3b001c3",
    0x1E95593: "4438a0b20000000f84ce000000c5fa1015f8090c04c5ea596064c5ea595068c5ea592df2a31204c5da5905eaa31204",
}.items():
    signature = bytes.fromhex(code)
    require(exe.get_data(site, len(signature)) == signature, f"POV input and orbit at {site:X}")

require(struct.unpack_from("<5I", addresses) == (5, 1, 16, 244, 0), "Address Library header")
for i, expected in {
    64135: 0xB99C40, 47401: 0x5DE3B0, 413769: 0x4B98150,
    57651: 0x95A250, 105062: 0x1B52510, 102961: 0x1A6BF80,
    925959: 0x5F55448, 433638: 0x4C426B0,
    915607: 0x5F26F90, 944497: 0x61FAE94, 82623: 0x12E5910, 102689: 0x1A368A0,
    82620: 0x12E28F0, 102688: 0x1A36560, 915610: 0x5F26FB0,
    113514: 0x1E9B560, 113497: 0x1E98380, 113452: 0x1E92ED0,
    101068: 0x193CC40, 63258: 0xB380B0, 926258: 0x5F56200, 926252: 0x5F561C0,
    147406: 0x2BE4750,
    431020: 0x4C27500, 498033: 0x4EF0D60,
    452365: 0x4CBBBB0, 452367: 0x4CBBBD8,
    452371: 0x4CBBB88, 452463: 0x4CBC2E8, 938464: 0x61E23E0,
    82710: 0x12EDC50, 883588: 0x5E6D6E8,
    498008: 0x4EF0380, 498139: 0x4EF2890, 498258: 0x4EF4990,
    478216: 0x4D8CD48, 883420: 0x5E61438,
    452447: 0x4CBC448, 459751: 0x4D05BC8,
    936961: 0x5FBF9AC, 926204: 0x5F55FA0,
    433847: 0x4C43F70, 497979: 0x4EEFB60, 472039: 0x4D6A920,
    922868: 0x5F43230, 937788: 0x61DD460, 937580: 0x5FD9B80,
    123821: 0x22C8E80, 123862: 0x22CC350, 36021: 0x2C5C60,
}.items():
    require(rva(i) == expected, f"Address Library ID {i}")

for table, slot, expected in [
    (498033,0x4F,0x2BE4750),
    (452365,2,0x1A6CF90), (452367,2,0x1A6CF70),
    (452371,2,0x1A6CFB0), (452463,13,0x1A3A4D0),
    (478216,0x49,0x2BD46C0), (478216,0x4A,0x2BD4750),
    (478216,0x4F,0x2BD5000), (478216,0x50,0x2BD4840),
    (452447,0x137,0x193B410),
    (452447,0x17E,0x1A338B0), (497979,0x3E,0x2BD2C30), (472039,0x3E,0x2BD2C30),
    (497979,0x49,0x2BD21E0), (497979,0x4A,0x2BD23A0),
    (472039,0x49,0x2419B00), (472039,0x4A,0x24199D0),
    (498008,0x4E,0x2BD87C0), (498008,0x4F,0x2BDD030), (498008,0x56,0x2BDB590),
    (498139,0x4E,0x2BD87C0), (498139,0x4F,0x2BDD030), (498139,0x56,0x2BDB590),
    (498258,0x4E,0x2BD87C0), (498258,0x4F,0x2BDD030), (498258,0x56,0x2BDB590),
    (433847, 1, 0x12C5730), (497979, 0x4F, 0x2BD5000), (472039, 0x4F, 0x2BD5000),
    (452447, 0x78, 0x1960AB0), (452447, 0x98, 0x1A1FF70), (452447, 0x10D, 0x18E4540),
    (459751, 25, 0x1E9A660),
    (459617, 12, 0x1E834C0), (459751, 12, 0x1E954A0),
]:
    require(virtual(table, slot) == expected, f"virtual method {table}:{slot}")

# Verify the instructions that consume the input fields and dispatch scene traversal.
require(struct.unpack("<Q", exe.get_data(0x4CC9DC8 + 0x9D0, 8))[0] ==
        exe.OPTIONAL_HEADER.ImageBase + 0x1B07160, "tracer visual update")
for addr, raw in {
    # Normal reach and the separate teammate picker, Steam 1.16.244.
    0x16C1F4: "c5fa10153086d904488d156582ad04488d0d7eaddb05e8819e1900",
    0x4C44468: b"fActivatePickLength:Interface\0".hex(),
    0x4C44488: b"fActivatePickLengthTeammate:Interface\0".hex(),
    0x4F0482C: struct.pack("<f", 2.4).hex(),
    0x4F04AD8: struct.pack("<f", 15).hex(),
    0x12E49EE: "4533c0488b1538e8c504488bcbe8b01a86ff33d2c5f82f05a625c404721aeb02",
    0x12E32E8: "4180782e4b490f44d04885d2741ae81526000084c0750d488b7d8048897d38e901100000",
    0x12E49BC: "488b5db84885db745f488bd3e8430f00000fb6f84c8d838c000000488bd3e80107000084c0742b483b5d3874254084ff7420",
    0x12E5910: "48895c2420574883ec60488bda40b7014885d20f84460200004883ba28020000000f8438020000",
    0x1A367B5: "488d5550488b0d70ca5004e8db00000090",
    0x1A367D5: "488d55a8488bcee8bf000000440fb6f8",
    0x1A368A0: "4889542410555356574154415541564157",
    0x1A5ECEC: "8b05a2c179043981740d0000",
    0x1A3658D: "440fb6a6780d00008b5d48",
    0x1A5EE12: "c5fa108e400f0000c5f25f2d6e814c04",
    # Original pitch branch, live target, smoothed zoom and signed offset.
    0x1E9B5BC: "4d8bf04c8bea488bf9",
    0x1E9B5D2: "c4411057edc57a1035098f0603",
    0x4F044E8: "0000803f",
    0x1E9BA21: "498bcfe81712aaffc57828c8eb08c57a108b80000000",
    0x1E9BA37: "483b1dfa59fc037408c57a108fe801000080bf8a02000000743dc4c17828cec441782fcd7315c5b25805bba70b04c5fa5e15b3a70b04c4c16a5fcdc5f2590d86a70b04c5f2599f28020000c5fa10542434c5ea5cf3eb06",
    0x1E9BAD7: "c5fa11b760020000",
    # Dialogue state, NiCamera child world composition and projection.
    0x4D7DFB0: b"DialogueMenu\0".hex(),
    0x1E8B175: "41b811000000488bd6488bc8e89a970000488d0573c3d902488903",
    0x1E8CFE2: "ba11000000488bcfe851c9ffff",
    0x2BD50AF: "498b49384885c9",
    0x2BD5007: "4885d274058b4a44",
    0x2BE47CF: "488bd7488bcee82608ffffc5fb1086b0000000",
    0x2BE480D: "488d9680000000488d4c2450e8d2080000",
    0x2BE5154: "c5fa103ac57a107204c57a107a08",
    # Player-only animation channels. Verify owner offsets, names and cache writes.
    0x1A3AD76: "4d8d67a0",
    0x1A3AED2: "488d15e7232803488d4c2468e89d0be900",
    0x1A3AF13: "48894610488d05920c28034889064c89661844896e0c",
    0x1A6CF90: "488b0549547704c5fa10405cc5fa114424088b44240889410cc3",
    0x4CBD2C0: b"fControllerMoveYRaw\0".hex(),
    0x1A3AF8C: "488d1545232803488d4c2470e8e30ae900",
    0x1A3AFCD: "48894610488d05000c2803488906498d47a04889461844896e0c",
    0x1A6CF70: "488b0569547704c5fa104060c5fa114424088b44240889410cc3",
    0x4CBD2D8: b"fControllerMoveZRaw\0".hex(),
    0x1A3A4EC: "488bfa4c8bf94533ed418bdd895d60e8b054ebff",
    0x1A3ADF6: "488d15ab242803488d4c2460e8790ce900",
    0x1A3AE37: "48894610488d05460d2803488906498d47a04889461844896e0c",
    0x1A6CFB0: "488b0529547704c5fa104058c5fa114424088b44240889410cc3",
    0x4CBD2A8: b"fControllerMoveXRaw\0".hex(),
    # Camera sweeps, native endpoint, compression and hit handoff.
    0x1E98A73: "c57a1144243048c744242800000000488d4424704889442420c4c17828dd4c8d442460488d542440488b7d90488bcfe87951ffff",
    0x1E98B68: "c57a1144243048c744242800000000488d45e84889442420c4c17828dd4c8d442450488d542440488bcfe88950ffff0fb6d0",
    0x1E98C9B: "c57a11442430488d4424604889442428488d4424704889442420c4c17828dd4c8d442450488d542440488b4d90e8534fffff0fb6d0eb72",
    0x1E98D08: "c57a1144243048c744242800000000488d4424704889442420c4c17828dd4c8d442450488d542440488b4d90e8e74effff0fb6d0",
    0x1E99108: "c4c17a118e6802000041837e5006410f95c14c8d442470498b4e48e8784effff",
    0x1E8DC20: "488bc448895810488970185557415541564157488d68b94881ece0000000",
    0x1E8DD09: "c786b40200000000803f",
    0x1E8DEE2: "c5fa1117c59258ccc5fa114f04c59a58c5c5fa11470841b501",
    0x1E8DF2B: "c5fa118eb4020000",
    0x1E8DFA0: "48895c241844884c24204889542410555657415441554156",
    0x1E99041: "c4417a118690010000c4c16258b694010000c4c17a11b694010000c4c15a58ae98010000",
    # Skin centering offsets and GPU instance origin.
    0x2BDCB1B: "c5fa105130c4416a5dc9c5fa104934c5f25ddbc5fa104138c5fa5de4c4416a5fd2c5f25fedc5fa5ff6",
    0x2BDCB89: "c5fa10942420010000c5f25ccac5fa114c2460c5fa11642464c5fa11742468",
    0x2BDCBDC: "488d44246048898424c0000000",
    0x2BDCC35: "c5fa10842420010000c5fa58642460c5fa108c2424010000c5f2585c2464c5fa10842428010000c5fa58542468",
    0x2BDF2F5: "c5fa5c00c5fa104c2464c5fa11442460c5f25c5004c5fa10442468c5fa11542464c5fa5c4808",
    # Bounds update, skinned sphere and rigid box.
    0x2BD87C0: "488bc4488958104889781855488d68a14881ecd0000000",
    0x2BD8815: "488b89b0010000",
    0x2BD8858: "e8f3e10100",
    0x2BD88D1: "c5f8108bb0000000c5fc108380000000",
    0x2BD8A01: "c5f8108bb0000000c5fc108380000000",
    0x2BD8AE8: "c5f8118300010000",
    0x2BD8B6A: "488bd7488bcbc5f877e8e8440000",
    0x2BDD0B7: "488d542420e83fa0ffff",
    0x2BD717D: "4983b9b0010000000f858a000000498b01488d542440498bc9ff90b0020000",
    0x2BD7215: "418b8108010000c4c17b108100010000c4c17a10910c010000",
    0x2BDB615: "c4c1781089b0000000c5f0c6e9ff",
    0x2BD4716: "ff9078020000488b06488bd7488bceff9070020000",
    0x2BD87EF: "8b811801000048c1e80dc548c6ceffc5f81175c7a801740ec5f857c0c5782ec80f8563030000",
    0x2BF6C61: "498b4238",
    # Third-person trail display and interpolation.
    0x1E88643: "c5f8114740c5f8104d27c5f8114f50c5f8104537c5f8114760c5fb104da7c5fb114f",
    0x1B0768F: "80bfa4030000007413418b842478010000c1e80ca8010f843e0e0000",
    0x1B07D93: "c687a403000001498b4500",
    0x1B07E47: "488d8da0020000e8fd727cfec57b1185d00200004489b5d8020000",
    0x1B07F6B: "c4432921d110c4432921d020c4432921d630c578115550c5781195c0020000",
    0x1B52A57: "488b0502aa68048b88c8020000894f2c488b0dc2073f04e80d95f1ffc5fa114724e9",
    0x1B07C4C: "498bd5488bcfc5f877e836110000c5f828c8",
    0x1B085CD: "4d85ed743a498bd5488bcfe8b3070000c5fa11442460",
    0x1B081C1: "4889bd58070000488d95a0020000488d8d60070000e815707cfec5f81085d0020000c5f8118590070000",
    0x1B08D90: "40534883ec40c5fa109124020000",
    0x2CF1F0: "41b803000000488d41084533c90f1f00",
    0x1B084E9: "4c8b87880300004d85c00f84d40000004d8b084d85c90f84c8000000",
    0x1B08522: "c4c279184840c4c170595020c5f828cbc5e0c6cb00c5e859d9c4c160584810c5f8114d904180784800",
    0x1B0856E: "c5fb1000c4c17b1141708b400841894178",
    # Save and load event timing, file selection and player controller placement.
    0x183C7BB: "0fb6d380f201fec2eb3f",
    0x183D184: "498bd7488bcee8e1d90000",
    0x1E840B4: "488b46484c896c24", # first person player camera and handle resolution
    0x1E840DD: "8b90b0000000488b0d96c2fd03e8518ba400",
    0x1E82E10: "8b90b0000000488b0d63d5fd03e81e9ea4",
    0x1841DBF: "498d8de00b0000e89542ffff498b9dc80b00004885db7447",
    0x1836060: "48895c240848896c24104889742418574883ec20488bf9488b",
    0x1841D36: "498945704c8d85b0000000488d5701488bc8ff1542ec1f0245897d78",
    0x1841BB4: "e8b78f0000904885db74",
    0x184AC3C: "498946704c8bc6488d5701488bc8ff15405d1f0245897e",
    0x18460B5: "b201498bcce801a90000",
    0x1850A67: "0fb687640900008844242c89542428e8",
    0x193B410: "48895c24105556574154415541564157",
    0x193B43D: "e8ce2f21ff498d4e60488b014533c048",
    0x193B4C2: "488bbf580400004885ff0f84c9000000",
    0x193B512: "ff9040020000c5c857f6c5f811742430",

    # Player pack FX node composition, retained outlet and particle refresh.
    0x2BD223B: "ff9078020000",
    0x2BD2455: "ff9078020000",
    0x2BD26A0: "ff9078020000",
    0x2BD2884: "ff9078020000",
    0x2BD50BC: "498b81180100004883e98048c1e82da8017457",
    0x2BD5126: "4d8d4140488d542420c5f877e8191974fd",
    0x2628B42: "488b4610488b4c07084885c97409c5f828cee887680200488b4e18",
    0x264F3E0: "488bc44889580855488d68e84881ec10010000c5f82970e8488bd9488b4938",
    0x2573100: "e86bbb0d00eb03488bc748897424684889442470",
    0x2573142: "488b4cc808e8f4be0d00",
    0x264EE6F: "f685c8000000157471488b8fb00100004885c9",
    0x264EE97: "488b4d204883e980c5f81001c5f8118730010000",
    0x188930A: "e871f7d900488b0dea689604e8b58bda00",
    0x1889449: "e832f6d900488b0dab679604e8768ada00",
    # BSParticle source, world composition and particle simulation reads.
    0x264EA43: "4889bbb0010000", 0x264EA8D: "488983b0010000",
    0x264F1D4: "498b0633d2498bceff9078020000", 0x264F2D4: "498b8eb00100004885c9",
    0x26342A1: "4c8bb608060000", 0x263438D: "c4c17810be80000000",
    0x2634841: "c4c17810ae80000000c4c17810b690000000c4c17810bea0000000c4c17810a6b0000000",
    0x2634A73: "c4c17810be80000000c4c17810ae90000000c4c17810b6a0000000",
    0x2BD4716: "ff9078020000", 0x2BD480B: "ff9078020000", 0x2BD4861: "ff9078020000",
    # Visual beam record, player bit, world sample and mutable outputs.
    0x102BD40: "488bcee8b81ff9ff4584e4743684c07432", 0x102BD89: "4883c640",
    0xFBDD00: "488bc4555356574154415541564157488da878f7ffff4881ec48090000",
    0x102C19C: "483b159552e3047504b001eb0233c08844", 0xFBD6DC: "0fb68424b8000000884739",
    0xFBDD97: "488b51104885d20f84ec0b0000", 0xFBDDD1: "c5f8109280000000c5f8115530",
    0xFBDE05: "c5f8108ab0000000c5f8114d6044386739", 0xFBDEA2: "488b5710c5fb1082b0000000",
    0xFBE34B: "488b4710c59a5ca0b8000000", 0xFBEA01: "0fb647384c8d9c2448090000",
    # Player display source projected through the world camera.
    0xFBDE12: "4438673974194c8d4560488d5560488b0d39f62105e8545bed00",
    0x1E9399D: "488b8988010000483bc10f856a020000", 0x1E93A0E: "488b9880000000",
    0x1E93A2A: "e83119ffff", 0x1E854C6: "c5f8108580000000c5f8114140",
    0x1E854ED: "c5fb1085b0000000c5fb1141708b85b8000000894178",
    0x1E93B53: "e8a8fdd400c5fa1083b0000000", 0x1E93B92: "c5ea51ea",
    0xFBE7FE: "48895f18", 0xFBE345: "884738", 0xFBE9AC: "44896f34",
    0x12C62B3: "837950140f93c3",          # third-person state check
    0x12C62CB: "488b07488bcfff90f00b000084c0", # camera-relative movement predicate
    0x12C630E: "488b4810c5fa108130020000c5fa5c4c2430", # state yaw - actor yaw
    0x12C8F6D: "c5f82eb9381100007517c5385405a1d6c303",
    0x12C8FA3: "e8c4192002c57828d0", # explicit pitch
    0x68CBEC: "c5fa106d08c5fa105d004584e40f84a8000000",
    0x2BDD045: "488bd3488bcf488b5c24304883c4205f", # restored registers before tail
    0x2BDC390: "488bc453565741544155415641574881ec500200",
    0x2BDC4A1: "c44178109680000000c57811542470", # rigid world read
    0x12BC6D5: "488b4f408b433889410c488b4f408b433c894110",  # stick look X/Y
    0x12BC7B4: "c5f8570db49ec403",  # mouse Y negated
    0x12C967E: "c5fa10052663cf04",  # input real-time delta
    0x1E95575: "4883c264488bce41ffd0", # current look pair to third-person camera
    0x1E9A796: "c5fa590d02b80b04c5f2592d02521204", # same angular scaling for both axes
    0x1E9A7AD: "c5e25905ebb70b04c5fa590deb511204",
    0x12C595C: "488d4e58e8bbedffff",  # manager +58, sensitivity pass
    0x12C5980: "c5fb104664c5fb1186",  # current look XY to history
    0x12C59C7: "4488b6d4010000",      # active input path
    0x12C8E1C: "c5fb1077588b4760",    # move XY and Z
    0x12C8DEE: "c5fa104764",          # look X
    0x12C8E0D: "c5aa594f68",          # look Y
    0x12BD080: "4c8b41408b42384189",  # thumbstick
    0x12BC79D: "c5fa2a4338c5fa1140",  # mouse X
    0x12BC7BC: "c5fa114810",          # mouse Y
    0x1A2BE17: "488b99e80d0000",      # first person root
    0x1A1FF70: "c5fa108138110000c3",  # player effective gravity
    0x1E843AC: "ff9048020000",        # first person scene update
    0x1E963ED: "ff9048020000",        # third person scene update before any plugins load
    0x2419B87: "ff9078020000",        # BSFadeNode world update
    0x241A479: "ff9078020000",        # BSFadeNode partial transform update

    # BSGeometry updates its world transform, then builds the skin palette.
    0x2BDD040: "e8bb7fffff",          # call 2BD5000
    0x2BDD055: "e936f3ffff",          # jump to 2BDC390
    0x2BDC46E: "498b9eb0010000 4885db 0f8525050000",  # geometry+1B0 -> skin
    0x2BDC9A3: "488b5b38 4885db 0f8490050000",        # skin+38 -> root, skip null
    0x2BDCAB1: "c5fc108380000000",    # first 32 bytes of root world at +80
    0x1E8B7D4: "41 B8 13 00 00 00",       # Photo Mode camera state ID
    0x1E8B7E6: "48 8D 05 3B C6 D9 02",    # PhotoModeCameraState vtable
    0x1E8B95A: "4C 89 BE 20 02 00 00",    # cameraStates[19]
    0x2BDCAC2: "c5fc1083a0000000",    # remaining 32 bytes at +A0
    0x2BF70EE: "498b4318 4a8b0c08 498b4328 4883e980 49890c01",  # bone+80 -> skin world array
    0x2BDCAF7: "4d8b86b0010000 418b4820",  # R8 = skin, count at +20
    0x2BDCB06: "498b4028 488d14c8",        # pointer array at +28, 8 bytes per element
    0x2BDCC09: "4c89b424d8000000",        # packet+18 = geometry
    0x2BDCC21: "488d9424c0000000 498d4820 c5f877",  # RDX = packet, RCX = skin+20
    0x2BDCC30: "e8fb250000",              # palette call to 2BDF230
    0x2BDCC35: "c5fa10842420010000 c5fa58642460",  # restore centering offset

    # The callee accepts a count and a pointer to nullable NiTransform pointers.
    0x2BDF230: "4c8bdc 56 4881ecd0000000",  # start of the checked callee prologue
    0x2BDF23B: "8b01 488bf2 85c0 0f84bb010000",  # count, save packet, skip empty
    0x2BDF248: "49895b08",            # save RBX before loading the array pointer
    0x2BDF24C: "488b5908",            # array pointer from RCX+8
    0x2BDF254: "488d2cc3",            # end = array + count * 8
    0x2BDF280: "488b13 4885d2 0f841d010000",  # skip a null transform
    0x2BDF2B1: "c5f81002 488b06 4c8b4e18 4c8b4610",  # axis 0, center, geometry, inverse root
    0x2BDF2C6: "c5f8104a10",          # axis 1
    0x2BDF2D1: "c5f8104220",          # axis 2
    0x2BDF2EA: "c5f8104230 c5f811442460 c5fa5c00",  # translation and scale, subtract center
    0x2BDF31B: "488b4608 488d542430",  # bone index pointer and transform copy
    0x2BDF32A: "4d8b89b0010000 8b38",  # geometry+1B0 and bone index
    0x2BDF33F: "e8bc64ffff",           # build bone matrix
    0x2BDF371: "488b4620",             # packet+20 -> output buffer pointer
    0x2BDF398: "c5f81104d1 c5f81174d110 c5f81164d120",  # 48 bytes per matrix
}.items():
    expected = bytes.fromhex(raw)
    require(exe.get_data(addr, len(expected)) == expected, f"game instruction {addr:X}")

# Match the optional installation guards themselves as well as the
# independent expected bytes above. A typo would silently skip a feature.
plugin = (root / "src/plugin.cpp").read_text(encoding="utf-8")
for key, addr in {
    "repeatDraw": 0x1B0768F,
    "repeatSet": 0x1B07D93,
    "trailProjection": 0x1B08541,
    "projectionEntry": 0x95A250,
    "projectionEnd": 0x95A2BA,
    "throwOwner": 0x1B52537,
    "throwPlayer": 0x1B52664,
    "throwType": 0x1B5294C,
    "throwAngles": 0x1B52A57,
    "throwPitchEntry": 0x1A6BF80,
    "solverOwner": 0x1E983E8,
    "heightCall": 0x1E984E8,
    "heightEntry": 0x1E92ED0,
    "cameraPair": 0x1E96840,
    "cameraNodes": 0x1E9B92F,
    "requestPitch": 0x1E9BA21,
    "pitchEntry": 0x193CC40,
    "scaleEntry": 0xB380B0,
    "scaleCall": 0x1E9BAD7,
    "aimState": 0x1E95DE7,
    "aimZoom": 0x1E95EF9,
    "aimBackup": 0x1E95FEA,
    "zoomBlend": 0x1E9BBCB,
    "armHeading": 0x1E9BCEB,
    "skipCamera": 0x1E8DC78,
    "skipState": 0x1E8DD25,
    "directActor": 0x12E32E8,
    "teammate": 0x12E49BC,
    "pickActor": 0x12E5910,
    "delayedUse": 0x1A367B5,
    "directUse": 0x1A367D5,
    "resolvedUse": 0x1A368A0,
    "commandHandle": 0x1A5ECEC,
    "commandMode": 0x1A3658D,
    "pickLength": 0x1A5EE12,
    "farMode": 0x1E9BA37, "stateOwner": 0x1E9B5BC,
    "composition": 0x2BE47CF, "projection": 0x2BE480D,
}.items():
    raw = plugin.split("std::uint8_t " + key + "[]{", 1)[1].split("}", 1)[0]
    signature = bytes(int(v, 16) for v in re.findall(r"0x[0-9A-Fa-f]{2}", raw))
    require(len(signature) >= 8 and exe.get_data(addr, len(signature)) == signature and
            f"matchesBytes(0x{addr:X},{key})" in plugin, f"camera hook guard {key}")

for at, target in [(0x1B52A6E,0x1A6BF80), (0x1B08558,0x95A250),
                   (0x1E984EB,0x1E92ED0), (0x1E9686F,0x1E98380),
                   (0x1E9BA24,0x193CC40), (0x1E9BAE2,0xB380B0)]:
    op, displacement=struct.unpack("<Bi",exe.get_data(at,5))
    require(op==0xe8 and at+5+displacement==target, f"native camera call {at:X}")
require("wrap(0x1E984EB,RZGCameraHeight,0x1E92ED0)" in plugin and
        "wrap(0x1E9686F" not in plugin, "pre-sweep correction does not replace the EVA adapter")

# Read the shipped pack graph locally. No game data is included in the mod.
def verify_jet_graph():
    import xml.etree.ElementTree as ET
    import zlib
    path = b"meshes/animtextdata/tables/graphs/fxboosterpack.agx"
    with (game / "Data/Starfield - Animations.ba2").open("rb") as archive:
        magic, version, kind, count, names = struct.unpack("<4sI4sIQ", archive.read(24))
        require((magic, version, kind) == (b"BTDX", 2, b"GNRL"), "animation archive type")
        archive.seek(names)
        for index in range(count):
            size, = struct.unpack("<H", archive.read(2))
            if archive.read(size).lower().replace(b"\\", b"/") == path:
                break
        else:
            raise RuntimeError("Stock booster pack graph missing")
        archive.seek(32 + index*36 + 16)
        offset, packed, length = struct.unpack("<QII", archive.read(16))
        archive.seek(offset)
        contents = archive.read(packed or length)
        if packed:
            contents = zlib.decompress(contents)
        require(len(contents) == length, "pack graph size")
    graph = ET.fromstring(contents)
    def fields(node):
        return {row[0].findtext("value"): row[1].findtext("value")
                for row in node.findall("property_sheet/row") if len(row) == 2}
    expected = {"noGravThrustRight": ["fControllerMoveXRaw !lessthan! -0.4"],
                "noGravThrustLeft": ["fControllerMoveXRaw !greaterthan! 0.4"],
                "noGravThrustTop": ["fControllerMoveZRaw !lessthan! -0.2"],
                "noGravThrustBottom": ["fControllerMoveZRaw !greaterthan! 0.2"],
                "noGravThrustMiddle": ["fControllerMoveYRaw !lessthan! -0.2",
                                       "fControllerMoveYRaw !greaterthan! 0.2"]}
    sequences = {}
    for node in graph.iter("node"):
        if node.findtext("node_type") == "NT_EFFECT_SEQUENCE":
            key = fields(node).get("Sequence Name")
            if key in expected:
                sequences.setdefault(key, []).extend(fields(link).get("Condition") for link in node.findall("input/link"))
    for name, condition in expected.items():
        require(sorted(sequences.get(name, [])) == sorted(condition), name + " direction and threshold")
    require(b"(fControllerMoveXRaw !greaterthan!= -0.4) !ampersand! (fControllerMoveXRaw !lessthan!= 0.4)"
            in contents, "neutral band releases the side jets")

verify_jet_graph()

name = "RealZeroGMovement"
package = root / "Data/SFSE/Plugins"
dll = pefile.PE(str(package / (name + ".dll")))
require(dll.FILE_HEADER.Machine == 0x8664 and dll.is_dll(), "x64 DLL")
exports = {x.name: x.address for x in dll.DIRECTORY_ENTRY_EXPORT.symbols}
require(set(exports) == {b"SFSEPlugin_Load", b"SFSEPlugin_Version", b"RZG_EvaViewAppliedR1"}, "SFSE exports and optional R1 acknowledgement")
metadata = dll.get_data(exports[b"SFSEPlugin_Version"], 536)
require(struct.unpack_from("<II", metadata) == (1, 0x01010110), "SFSE metadata format 1 and plugin version 1.1.17.0")
require(metadata[8:264].split(b"\0")[0] == name.encode(), "plugin name")
require(struct.unpack_from("<4I", metadata, 520) == (4, 8, 0x01100F40, 0), "SFSE runtime and flags")
require(not any(x.dll.lower().startswith((b"lmos", b"letmeout")) for x in dll.DIRECTORY_ENTRY_IMPORT),
        "no spacewalk imports")
require(not any(b"cinematicconversationcamera" in x.dll.lower() for x in dll.DIRECTORY_ENTRY_IMPORT),
        "dialogue camera remains optional")
# The release must not enable the CommonLibSF log sink or collect flight samples for reports.
source = "\n".join(p.read_text(encoding="utf-8") for p in sorted((root / "src").glob("*"))
                   if p.suffix in {".cpp", ".hpp", ".asm"})
require('GetModuleHandleW(L"CinematicConversationCameraSF.dll")' in plugin,
        "camera selection depends on the loaded plugin")
require("0x1E8C08C" not in source and "afterDirector" not in source and "playerLens(" not in source,
        "no post-director hook or manual camera recomposition")
require("WritePrivateProfile" not in source, "no writes to camera INIs")
require("SFSE::Init(sfse, {.log = false," in source, "plugin file logging disabled")
for token in ("diagnostics", "rex::info(", "rex::error(", "rex::warn(", "rex::debug(", "rex::trace(",
              "spdlog::", "nextreport", "eyeangle", "eyegap", "stagedcameraupdates", "cameraupdates",
              "skinupdates", "emitterupdates", "particlecalls", "nozzlematches", "outputdebugstring"):
    require(token not in source.lower(), f"production code excludes {token}")
config = (package / (name + ".ini")).read_text(encoding="utf-8")
require("diagnostics" not in config.lower(), "release settings")
require([x for x in config.splitlines() if x and not x.startswith(("[",";"))] == ["ToggleModeVK=119"],
        "only the mode hotkey is exposed")
binary = (package / (name + ".dll")).read_bytes()
require(b"RZG_ZeroGSwitch" in binary, "linked optional switch item identity")
require("ToggleModeVK".encode("utf-16-le") in binary and
        all(k.encode("utf-16-le") not in binary for k in ("CenterOnSwitch","GamepadModeToggle")),
        "one keyboard toggle with no alternate switch settings")
require(bytes.fromhex("84c07505c441782fcd") in binary, "pitch guard and fallback comparison linked")
for marker in ("Diagnostics", "Zero G {} roll=", "Player input callback active", "Active player jet refresh",
               "Zero G pose", "Zero G save event", "Zero G view restored", "Test 9 ready", "RealZeroGMovement.log"):
    for encoding in ("ascii", "utf-16-le"):
        require(marker.encode(encoding) not in binary, f"no {encoding} {marker} in plugin")
for ext, sha in json.loads((root / "checksums.json").read_text()).items():
    require(hashlib.sha256((package / (name + "." + ext)).read_bytes()).hexdigest() == sha.lower(), ext + " digest")
print(f"{checks} game, address, and plugin checks passed.")

