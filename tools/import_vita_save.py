#!/usr/bin/env python3
"""Convert decrypted Chaos Rings Vita saves, or iOS ones, to the ports' save formats.

Python 3.9+, standard library only. See docs/VITA_SAVES.md. Input files are
never modified. --output is explicit; existing files require --replace and
are backed up before replacement. The same tool is shipped in all four ports.
"""
import argparse
import base64
import binascii
from collections import Counter
from datetime import datetime, timezone
import errno
import hashlib
import json
import math
import os
from pathlib import Path
import shutil
import struct
import sys
import tempfile


TITLES = {"cr1": ("PCSG00497", 0), "omega": ("PCSG00499", 10),
          "cr2": ("PCSG00498", 20), "cr3": ("PCSG00457", 30)}
CR3_DUNGEONS = [f"t{i:02}" for i in range(1, 6)] + [f"d{i:02}" for i in range(1, 18)] + ["e00"]
CR3_CHARS = ("", "NA", "LE", "DA", "EL", "AL", "JO")
# _chk_geneplateno: scenario-local flags encode these character-specific entries.
OMEGA_GENES = ((85, 114, 116, 0, 135, 187, 189, 0),
               (86, 82, 117, 0, 136, 188, 190, 0),
               (119, 0, 0, 0, 0, 0, 0, 0),
               (85, 87, 83, 0, 135, 137, 131, 0),
               (86, 82, 84, 0, 136, 190, 132, 0),
               (114, 81, 116, 0, 187, 189, 133, 0),
               (82, 88, 117, 0, 188, 134, 138, 0))
# _prty_init_equip's levels for Omega's records 3..9: a record's level-up growth (pcparam_change_lv)
# counts from max(20, its start) - Dante's scenario-0 record starts at 32 with no bonus
OMEGA_START = (3, 1, 5, 32, 1, 1, 1)
OMEGA_AREAS, OMEGA_MAPS = 11, 215  # the port's kNumAreas / kNumMaps: a save past them won't load


class InvalidSave(ValueError):
    pass


def unpack(data, fmt, offset):
    return struct.unpack_from("<" + fmt, data, offset)


def integer(data, offset):
    return unpack(data, "i", offset)[0]


def crc(data):
    return (~binascii.crc_hqx(data[2:], 0xffff)) & 0xffff


def binary(path, size, data=None):
    data = path.read_bytes() if data is None else data
    if len(data) != size or unpack(data, "H", 2)[0] != 0x3f6:
        raise InvalidSave(f"{path.name}: wrong size or version")
    if unpack(data, "H", 0)[0] != crc(data):
        raise InvalidSave(f"{path.name}: checksum mismatch")
    return data


def line(key, values):
    return key + " " + " ".join(str(int(v)) if isinstance(v, bool) else str(v) for v in values)


def flags(data, offset, size):
    return [i for i in range(size * 8) if data[offset + i // 8] & (1 << (i % 8))]


def pairs_line(key, values):
    return line(key, [f"{k}={v}" for k, v in sorted(values.items()) if v])


def finite(values):
    if not all(math.isfinite(v) for v in values):
        raise InvalidSave("non-finite field position or rotation")
    return values


def play_seconds(data):
    # MuCom_GetPlayTimeDate: hours at +4, milliseconds within the hour at +8.
    return integer(data, 4) * 3600 + integer(data, 8) / 1000


def records(data, offset, count, omega, active=0):
    out = []
    for c in range(count):
        o = offset + 0x4c * c
        level = unpack(data, "H", o + 0x48)[0]
        if level == 0 and omega and c == 3:  # unused guest record
            level = 1
        if not 1 <= level <= (255 if omega else 100):
            raise InvalidSave(f"invalid character {c} level: {level}")
        # (0..2 are the active scenario's block: their start is that block's records')
        start = OMEGA_START[(4 + 3 * active + c if c < 3 else c) - 3] if omega and 0 <= active < 2 else 1
        n = max(0, level - max(20, start))
        growth = [10 * n, n, n, n, n, n] if omega else [5 * n * (n + 1)] + [n * (n + 1) // 2] * 5
        total = [integer(data, o + 0xc)] + [unpack(data, "H", o + k)[0] for k in (0x16, 0x1c, 0x20, 0x24, 0x28)]
        # The original combines growth, seeds and skill points. Keep the exact
        # total as growth + boosts; do not add growth a second time on import.
        boosts = [a - b for a, b in zip(total, growth)]
        values = [c, level, integer(data, o), integer(data, o + 8), unpack(data, "H", o + 0x14)[0]]
        values += list(unpack(data, "3H", o + 0x2a)) + [0] * 4 + list(unpack(data, "4H", o + 0x30)) + boosts
        out.append(line("party", values))
    return out


def bag(data, offset, size, omega=False):
    result = Counter()
    if omega:
        for i in range(offset, offset + size, 4):
            item, count = unpack(data, "2H", i)
            if item and count:
                result[item] += count
    else:
        for word in unpack(data, f"{size // 2}H", offset):
            item, count = word & 0x1ff, word >> 9
            if item and count:
                result[item] += count
    if any(n > 99 for n in result.values()):
        raise InvalidSave("inventory count exceeds 99")
    return result


def cr1_saves(data, stamp):
    fs = flags(data, 0x20, 0x200)
    common = bag(data, 0x980, 0x140)
    bags = [bag(data, 0x580 + r * 0x100, 0x100) for r in range(4)]
    # Equipment for every character is accessible regardless of the active pair.
    gear = Counter({k: v for b in bags for k, v in b.items() if 201 <= k <= 424})
    base = [line("flags", [f"{v:08x}" for v in unpack(data, "128I", 0x20)]),
            pairs_line("vars", dict(enumerate(unpack(data, "64i", 0x220)))),
            line("oz", [integer(data, 0xc)])] + records(data, 0x320, 8, False)
    base += [line("walkexp", unpack(data, "4i", 0xac0)), line("noencounters", data[0xc1b:0xc1f]),
             line("bands", data[0xc10:0xc14])]
    for r in range(4):
        base.append(line("treasure", [r] + list(unpack(data, "30h", 0xb20 + r * 0x3c))))
    saves = {}
    active = data[0xc18]
    if active >= 4:
        raise InvalidSave("invalid active route")
    for r in range(4):
        if not data[0xc14 + r]:
            continue
        x, y, z, yaw = finite(unpack(data, "4f", 0xad0 + r * 0x14))
        area, map_id = unpack(data, "2H", 0xae0 + r * 0x14)
        items = common + Counter({k: v for k, v in bags[r].items() if not 201 <= k <= 424}) + gear
        for item in range(81, 89):
            if item + r * 16 + 0xf59 in fs:
                items[item] = 1
        for item in range(131, 139):
            if item + r * 16 + 0xf2f in fs:
                items[item] = 1
        rows = ["CRSAVE 1", line("area", [area]), line("map", [map_id]), line("pos", [x, y, z]),
                line("yaw", [math.radians(yaw)]), line("leader", [r * 2]),
                line("play", [play_seconds(data)]), line("saved", [stamp]), pairs_line("items", items)] + base
        saves[f"save{r + 1}.dat"] = "\n".join(rows) + "\n"
    if f"save{active + 1}.dat" not in saves:
        raise InvalidSave("active route has no saved position")
    saves["resume.dat"] = saves[f"save{active + 1}.dat"]
    return saves


def omega_saves(data, stamp):
    fs = set(flags(data, 0x24, 0x280))
    common = bag(data, 0x119c, 0x300, True)
    bags = [bag(data, 0x79c + s * 0x500, 0x500, True) for s in range(2)]
    # Character-specific genes live in flags, not the inventory arrays.
    for sc, rows in enumerate((OMEGA_GENES[:3], OMEGA_GENES[3:])):
        for r, row in enumerate(rows):
            for k, item in enumerate(row):
                if item and (0x1004 if sc == 0 else 0x1024) + r * 8 + k in fs:
                    bags[sc][item] = 1
    active = data[0x1550]
    if active >= 2:
        raise InvalidSave("invalid active scenario")
    money = list(unpack(data, "2i", 0xc))
    party = records(data, 0x4a4, 10, True, active)
    # The active records are authoritative; copy them back into that scenario's block.
    for k in range(3):
        party[4 + 3 * active + k] = party[k].replace(f"party {k} ", f"party {4 + 3 * active + k} ", 1)
    base = ["wornbag 1", "scenario_genes 1", line("flags", [f"{v:08x}" for v in unpack(data, "160I", 0x24)]),
            pairs_line("vars", dict(enumerate(unpack(data, "128i", 0x2a4)))),
            line("walkexp", list(unpack(data, "2i", 0x149c)) + [0, 0]),
            line("noencounters", list(data[0x1548:0x154a]) + [0, 0])]
    for sc in range(2):
        base.append(line("treasure", [sc] + list(unpack(data, "30h", 0x14cc + sc * 0x3c))))
    saves = {}
    for sc in range(2):
        if not data[0x1546 + sc]:
            continue
        x, y, z, yaw = finite(unpack(data, "4f", 0x14a4 + sc * 0x14))
        area, map_id = unpack(data, "2H", 0x14b4 + sc * 0x14)
        if area >= OMEGA_AREAS or map_id >= OMEGA_MAPS:  # (a suspend save failing here keeps the manual resume)
            raise InvalidSave(f"invalid Omega place: area {area}, map {map_id}")
        mine = common + bags[sc]
        block = list(party)
        for k in range(3):
            block[k] = block[4 + sc * 3 + k].replace(f"party {4 + sc * 3 + k} ", f"party {k} ", 1)
        # _prty's pair and leader arrays immediately precede the active scenario.
        scenario = [sc] + list(unpack(data, "4b", 0x154a)) + list(data[0x154e:0x1550]) + [money[1 - sc]] + list(data[0x1544:0x1546])
        rows = ["CRSAVE 1", line("area", [area]), line("map", [map_id]), line("pos", [x, y, z]),
                line("yaw", [math.radians(yaw)]), line("leader", [data[0x154e + sc]]),
                line("play", [play_seconds(data)]), line("saved", [stamp]),
                line("scenario", scenario), line("oz", [money[sc]]), pairs_line("items", mine),
                pairs_line("otherbag", bags[1 - sc])] + base + block
        saves[f"save{sc + 1}.dat"] = "\n".join(rows) + "\n"
    if f"save{active + 1}.dat" not in saves:
        raise InvalidSave("active scenario has no saved position")
    saves["resume.dat"] = saves[f"save{active + 1}.dat"]
    return saves


def cr2_options(system):
    """The system save's options (+0x80, Cr3OptionData: the BGM, SE and voice volumes as floats - 50.0 a
    fresh one's - then the language, then the screen's byte) as CR2-U's "options" line wants them: the
    language, the quality, the three volumes (0 .. 100) - as the native importer (vita_import.hpp)"""
    def volume(o):
        v = unpack(system, "f", o)[0]
        return int(math.floor(v + 0.5)) if 0 <= v <= 100 else 50
    language = integer(system, 0x8c)
    return [language if 0 <= language <= 7 else 1, int(system[0x90] != 0), volume(0x80), volume(0x84), volume(0x88)]


def cr2_save(data, system, stamp):
    fs = flags(data, 0x630, 500)
    fs = [f for f in fs if f > 1000] + flags(system, 4, 0x7c)
    dungeon, area, active = unpack(data, "3i", 0x5f0)
    if not 0 <= dungeon <= 99 or not 0 <= area < 99:
        raise InvalidSave("invalid CR2 map")
    map_name = ("t01" if dungeon == 0 else f"d{dungeon:02}") + f"{area + 1:02}"
    x, y, z = finite(unpack(data, "3f", 0x600))
    q = finite(unpack(data, "4f", 0x610))
    rows = ["CR2-U save 1", line("flags", sorted(fs)), line("party", unpack(data, "2b", 0x37)),
            line("active", [active, data[0x622], data[0x623], data[0x620]])]
    for i in range(3):
        rows.append(line("pairs", [i] + list(unpack(data, "2b", 0x39 + 2 * i))))
    for i, n in enumerate(unpack(data, "300h", 0x40)):
        if i and n:
            rows.append(line("item", [i, n]))
    rows.append(line("oz", [integer(data, 0x298)]))
    for i in range(9):
        o = 0x340 + i * 0x4c
        mp, most = unpack(data, "2h", o + 0x10)
        rows.append(line("chara", [i, integer(data, o), integer(data, o + 4), -1 if mp >= most else mp] +
                         list(unpack(data, "8h", o + 0x3c)) + list(unpack(data, "5h", o + 0x1e))))
    for i in range(32):
        rows.append(line("sopia", [i, data[0x2a0 + i], integer(data, 0x2c0 + i * 4)]))
    box = [integer(data, 0x8a4)]
    for offset, count in ((0x8a8, 10), (0x8bc, 3), (0x8c2, 3)):
        box += [int(data[offset + 2 * i] != 0) + 2 * int(data[offset + 2 * i + 1] != 0) for i in range(count)] + [0] * (10 - count)
    rows += [line("owned", unpack(data, "I", 0x29c)), line("difficulty", [data[0x34]]),
             line("boxes", box), line("global", unpack(data, "32i", 0x824)), line("map", [map_name]),
             line("place", [x, y, z, 2 * math.atan2(q[1], q[3])]), line("saved", [stamp]),
             line("playtime", unpack(data, "I", 0x10)), line("options", cr2_options(system))]
    return "\n".join(rows) + "\n"


def inflate(data):
    # Bounded inflation also makes malformed input fail before allocating a huge buffer.
    import zlib
    decoder = zlib.decompressobj()
    try:
        out = decoder.decompress(data, 16 * 1024 * 1024)
    except zlib.error as err:
        raise InvalidSave("invalid compressed save") from err
    if not decoder.eof or decoder.unconsumed_tail or decoder.unused_data:
        raise InvalidSave("invalid or oversized compressed save")
    return out


def cr3_json(data):
    """a Vita CR3 save's document: its length, then its text - compressed or not"""
    if len(data) < 4:
        raise InvalidSave("truncated CR3 save")
    size = unpack(data, "I", 0)[0]
    if not 0 < size <= len(data) - 4:
        raise InvalidSave("invalid CR3 payload length")
    encoded = data[4:4 + size]  # some exports have stale bytes beyond the declared payload
    if encoded.startswith(b"^q7@#=0TmLx3MC5$"):
        if len(encoded) < 20 or unpack(encoded, "I", 16)[0] != len(encoded) - 20:
            raise InvalidSave("invalid CR3 compressed length")
        encoded = inflate(encoded[20:])
    return cr3_text(encoded)


def cr3_text(encoded):
    """the document of CR3's save text (an iOS save's whole content, a Vita one's payload)"""
    if len(encoded) % 2:
        raise InvalidSave("odd encoded CR3 payload length")
    decoded = bytearray()
    key = b"mediavision"
    for i in range(0, len(encoded), 2):
        high, low = [((encoded[j] + 1) & 0xff) ^ key[j % len(key)] for j in (i, i + 1)]
        if high > 15 or low > 15:
            raise InvalidSave("invalid CR3 encoded nibble")
        decoded.append(high * 16 + low)
    if not decoded.startswith(b"{"):
        try:
            decoded = inflate(base64.b64decode(decoded, validate=True))
        except binascii.Error as err:
            raise InvalidSave("invalid CR3 base64 payload") from err
    result = json.loads(decoded)
    if not isinstance(result, dict):
        raise InvalidSave("CR3 save is not an object")
    return result


def gene_values(g, uid, stocked):
    commands = g.get("commands", [-1] * 16)
    adds = g.get("add", [0] * 4)
    if len(commands) != 16 or len(adds) != 4:
        raise InvalidSave("invalid CR3 gene slots")
    return [g["masterId"], g.get("exp", 0), bool(g.get("locking", 0)), stocked, False] + commands + adds + [uid]


def cr3_save(doc):
    # (a section that isn't an object - "savedata": null - is a bad save, not a crash)
    sd, profile = doc.get("savedata"), doc.get("profile")
    field = sd.get("field") if isinstance(sd, dict) else None
    if not all(isinstance(x, dict) for x in (sd, profile, field)):
        raise InvalidSave("invalid CR3 savedata, profile or field section")
    dungeon, area = field["nDungeonNum"], field["nAreaNum"]
    if not 0 <= dungeon < len(CR3_DUNGEONS) or not 0 <= area < 99:
        raise InvalidSave("invalid CR3 area")
    area_name = CR3_DUNGEONS[dungeon] + f"{area + 1:02}"
    pos, quat = finite(field["vPosition"]), finite(field["qRotation"])
    if len(pos) != 3 or len(quat) != 4:
        raise InvalidSave("invalid CR3 field coordinates")
    party = sd["main_parties"]
    if len(party) != 5:
        raise InvalidSave("invalid CR3 party")
    rows = ["CR3-U save 1", line("flags", sorted(set(doc["flags"]))), line("cr3party", party),
            line("active", [field.get("nActivePC", 0), field["bChangeCharacterEnable"], field["bTabMenuEnable"], field["bEncountEnable"]]),
            line("select", [dungeon, field["nDungeonLevel"]]), line("area", [area_name]),
            line("place", pos + [2 * math.atan2(quat[1], quat[3])]),
            line("global", [doc.get("workFlags", {}).get(str(i), 0) for i in range(100)]),
            line("saved", [int(doc.get("clientTime", 0) // 1000)]),
            line("playtime", [int(profile.get("playtime", 0) * 20)]),
            line("cr3team", [profile["teamLevel"], profile.get("value", 0)])]
    for name, key in (("name", "mainChar"), ("team", "teamName"), ("pet", "petName"), ("food", "foodName")):
        value = profile.get(key, "")
        if any(c in value for c in "\n\r\0"):
            raise InvalidSave("invalid character in player name")
        rows.append(line("cr3name", [name, value]))
    counts = Counter()
    for item in doc["items"]:
        master = item["masterId"]
        counts[master] += item["count"]
        cat, local_id = divmod(master, 100000)
        tag = item.get("tag", "")
        if cat in (1, 2, 3):
            for ch, short in enumerate(CR3_CHARS[1:], 1):
                if "-M" + short in tag:
                    rows.append(line({1: "cr3weapon", 2: "cr3armour", 3: "cr3accessory"}[cat], [ch, local_id]))
        if item.get("enforceRemain", 0) > 0:
            rows.append(line("cr3attach", [master, item.get("enforceItem", 0), item["enforceRemain"]]))
    rows += [line("cr3item", [k, n]) for k, n in sorted(counts.items()) if n]
    uid = 0
    for stocked, group in ((False, doc["genes"]), (True, doc.get("geneStocks", []))):
        for g in group:
            uid += 1  # original active and stock identifiers overlap; give every gene a unique uid
            rows.append(line("cr3gene", gene_values(g, uid, stocked)))
            if not stocked:
                for ch, short in enumerate(CR3_CHARS[1:], 1):
                    if "-M" + short in g.get("tag", ""):
                        rows.append(line("cr3geneof", [ch, uid]))
    rows.append(line("cr3geneuid", [uid]))
    rows.append(line("cr3book", doc.get("geneCollections", [])))
    rows.append(line("cr3seen", sorted(set(doc.get("geneCollections", [])) - set(doc.get("geneCollectionMarks", [])))))
    rows.append(line("cr3money", [doc["gold"], doc["coin"], doc.get("usedCoin", 0), doc["GP"], doc.get("usedGP", 0), doc["geneStock"]]))
    rows.append(line("cr3days", [0, doc.get("vipDays", 0), doc.get("vipTrial", 0), doc.get("lastTime", 0), doc.get("cheer", 0)]))
    for sheet in doc.get("itemsheets", []):
        won = sheet["items"]
        rows.append(line("cr3sheet", [sheet["_id"], sheet.get("full", 0), False, True, len(won)] +
                         [v for n in won for v in (n, n > 0)]))
    for ch in doc["characters"]:
        rows.append(line("cr3mp", [ch["chara_id"], ch["MP"]]))
    for p in doc.get("presents", []):
        is_gene = p.get("category", 0) == 1
        vals = [p.get("masterId", 0), p.get("count", 1), p.get("from", 0), is_gene]
        if is_gene:
            vals += gene_values(p.get("gene", p), 0, False)
        rows.append(line("cr3present", vals))
    quest = doc.get("quest", {})
    rows += [line("cr3begun", quest.get("accepted", [])), line("cr3ended", quest.get("completed", [])),
             line("cr3offered", [i for i in quest.get("orders", []) if i]),
             line("cr3quests", [0, profile.get("questCount", 0), -100])]
    vs = doc.get("vs", {})
    mission, season = vs.get("mission", {}), vs.get("season", {})
    rows.append(line("cr3vs", [vs.get("score", 0), vs.get("totalScore", 0), vs.get("rewardsTotalScore", 0), vs.get("resetTime", 0),
                    mission.get("_id", 0), mission.get("score", 0), mission.get("totalScore", 0), mission.get("goal", 0),
                    mission.get("level", 0), mission.get("type", 0), mission.get("reward", 0), mission.get("earned", 0),
                    mission.get("geneLevel", 1), mission.get("teamLevel", 1), mission.get("geneLevelMax", 1), mission.get("teamLevelMax", 1),
                    mission.get("count", 0), season.get("_id", -1), season.get("totalScore", 0), season.get("count", 0), False,
                    vs.get("state", 0) != 0, bool(vs.get("earned", 0)), vs.get("tournament", 0),
                    doc.get("vs_prev_normal_tournament", -1), doc.get("vs_prev_special_tournament", -1)]))
    rows.append(line("cr3vsboosts", [v for x in vs.get("items", []) for v in (x["masterId"], x["count"])]))
    rows.append(line("cr3vscleared", vs.get("completed", [])))
    r = sd.get("records", {})
    rows.append(line("cr3records", [r.get(k, 0) for k in ("playtime", "killCount", "maxDamage", "vsTournamentCount", "acquiredGeneCount", "mergedGeneCount", "mergedGiftCount")]))
    for kind in ("tboxes", "gboxes"):
        for box in doc.get(kind, []):
            name = box["place"].removeprefix("ragdoll_")
            rows.append(line("cr3box", [box["area_no"], name, box.get("box_type", 0), int(kind == "gboxes"),
                            box.get("item_type", -1), box.get("item_no", -1), box["is_open"]]))
    opt = sd.get("option", {})
    rows.append(line("options", [opt.get("language", 0), opt.get("graphLevel", 1)] +
                     [int(opt.get(k, 100)) for k in ("volumeBGM", "volumeSE", "volumeVoice")]))
    return "\n".join(rows) + "\n"


def resolve(source, game):
    title, _ = TITLES[game]
    root = source if source.is_dir() else source.parent
    if (root / title).is_dir():
        root /= title
    return root


# The iOS apps keep the same saves in their Documents folder under other names: CR1's, Omega's and CR2's the Vita's records
# byte for byte, CR3's data001.bin .. data003.bin its slots 1 .. 3 (cr3_text). As the native importer's (vita_import.hpp)
RECORD_SIZE = {"cr1": 0xc24, "omega": 0x1558, "cr2": 0x910}


def ios_name(game, n):
    if game == "cr3":
        return f"data{n:03}.bin"
    return ("system.dat", "game.dat" if game == "cr2" else "data.dat", "cont.dat")[n]


def ios_saves(folder, game):
    """whether `folder` holds the game's iOS saves (CR1's and Omega's data.dat share the name: told by the size)"""
    if game == "cr3":
        return any((folder / ios_name(game, n)).is_file() for n in range(1, 4))
    p = folder / ios_name(game, 1)
    return p.is_file() and p.stat().st_size == RECORD_SIZE[game]


def ios_folder(chosen, game):
    """the folder of the game's iOS saves: the one chosen, its Documents, or a folder in it; None if there is none"""
    for p in (chosen, chosen / "Documents"):
        if ios_saves(p, game):
            return p
    found = []
    for child in sorted(chosen.iterdir()):
        try:
            found += [p for p in (child, child / "Documents") if ios_saves(p, game)][:1]
        except OSError:  # (one that can't be looked into: not the saves')
            continue
    if len(found) > 1:
        raise InvalidSave("several folders here hold iOS saves of this game: choose one of them")
    return found[0] if found else None


def convert(source, game):
    root = resolve(source, game)
    title, slot = TITLES[game]
    def path(n):
        return root / (ios_name(game, n) if ios else f"SAVEDATA{slot + n:04}.bin")
    ios = False
    if not any(path(n).exists() for n in (range(1, 4) if game == "cr3" else (1,))):
        chosen = source if source.is_dir() else source.parent
        found = ios_folder(chosen, game)
        if found is None and (game == "cr3" or not (chosen / ios_name(game, 1)).is_file()):
            raise InvalidSave(f"no saves of this game here (Vita: {path(1).name}, iOS: {ios_name(game, 1)})")
        root, ios = found or chosen, True  # (one of another size - another game's: told so by binary)
    outputs, notes, used = {}, [], {}  # used: source path -> digest of the very bytes converted
    def load(p, size=None):
        data = p.read_bytes()
        if size is not None:
            binary(p, size, data)
        return data, hashlib.sha256(data).hexdigest()
    def read(n, size=None):
        p = path(n)
        data, used[str(p)] = load(p, size)
        return data
    if game == "cr3":
        if not ios:
            read(0)  # include original global settings in the source manifest
        for i in range(1, 4):
            p = path(i)
            if not p.exists():
                continue
            doc = (cr3_text if ios else cr3_json)(read(i))
            outputs[f"save{i}.txt"] = cr3_save(doc)
            # Preserve original-only records (online metadata, achievements, alternate VS
            # loadouts, etc.) separately; the source export is never changed.
            sidecar = json.dumps(doc, ensure_ascii=False, indent=2) + "\n"
            try:
                sidecar.encode("utf-8")
            except UnicodeEncodeError:  # (a lone surrogate from a \ud800 escape: kept, as an escape)
                sidecar = json.dumps(doc, ensure_ascii=True, indent=2) + "\n"
            outputs[f"{'ios' if ios else 'vita'}-slot{i}.json"] = sidecar
    else:
        if game == "cr2":
            p = path(0)
            system, digest = load(p)
            binary(p, len(system), system)
            if len(system) not in (0x98, 0xb8):
                raise InvalidSave("invalid CR2 system file size")
            used[str(p)] = digest
            outputs["system.txt"] = "CR2-U system 1\n" + line("flags", flags(system, 4, 0x7c)) + "\n" + line("options", cr2_options(system)) + "\n"
            make = lambda d, stamp: {"save1.txt": cr2_save(d, system, stamp)}
        else:
            make = cr1_saves if game == "cr1" else omega_saves
        size = RECORD_SIZE[game]
        p = path(1)
        outputs.update(make(read(1, size), int(p.stat().st_mtime)))
        # A stale continue file must never take priority over a newly imported manual save.
        if game == "cr2":
            outputs["cont.txt"] = outputs["save1.txt"]
        suspend = path(2)
        if suspend.exists():
            try:
                d, digest = load(suspend, size)
                resume = make(d, int(suspend.stat().st_mtime))
                used[str(suspend)] = digest
                outputs["cont.txt" if game == "cr2" else "resume.dat"] = resume["save1.txt" if game == "cr2" else "resume.dat"]
            except (InvalidSave, OSError) as err:  # (the optional suspend unreadable too: the manual save still goes in)
                notes.append(f"Skipped suspend save: {err}. Using the valid manual save for resume.")
    if not any(k.startswith("save") for k in outputs):
        raise InvalidSave("no gameplay slots found")
    manifest = {"game": game, "title": "iOS" if ios else title, "notes": notes,
                "sources": used,
                "outputs": sorted(outputs)}
    outputs["vita-import.json"] = json.dumps(manifest, indent=2) + "\n"
    for name, text in outputs.items():  # (what a real import would fail to write, a dry run fails on too)
        try:
            text.encode("utf-8")
        except UnicodeEncodeError as err:
            raise InvalidSave(f"{name}: text that can't be written as UTF-8") from err
    return outputs, notes


PENDING = ".vita-import-pending.json"  # an import in progress: removed once every file is in place
# (a file made only where there is none - never over another, never through a link, a dangling one too)
NEW_FILE = os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, "O_NOFOLLOW", 0) | getattr(os, "O_BINARY", 0)


def new_file(path, data):
    """`data` into `path`, made by this call (FileExistsError: something is there); a failed write removes it"""
    fd = os.open(path, NEW_FILE, 0o666)
    try:
        with os.fdopen(fd, "wb") as out:
            out.write(data)
    except BaseException:
        Path(path).unlink(missing_ok=True)
        raise


def rename_new(src, dst):
    """`src` renamed to `dst` only where nothing is (FileExistsError: something is there): the whole file under that name,
    or nothing. Windows' rename never replaces; elsewhere the system's rename that doesn't (Linux renameat2
    RENAME_NOREPLACE, macOS renamex_np RENAME_EXCL). OSError where there is none: nothing made"""
    if os.name == "nt":
        os.rename(src, dst)
        return
    import ctypes
    libc = ctypes.CDLL(None, use_errno=True)
    if hasattr(libc, "renameat2"):
        result = libc.renameat2(-100, os.fsencode(src), -100, os.fsencode(dst), 1)  # (AT_FDCWD, RENAME_NOREPLACE)
    elif hasattr(libc, "renamex_np"):
        result = libc.renamex_np(os.fsencode(src), os.fsencode(dst), 4)  # (RENAME_EXCL)
    else:
        raise OSError(errno.ENOSYS, "no rename that never replaces a file here", str(dst))
    if result != 0:
        err = ctypes.get_errno()
        raise OSError(err, os.strerror(err), str(dst))  # (EEXIST: FileExistsError)


LOCK = ".vita-import.lock"  # (the game's own import and its recovery at start take it too: one in a profile at a time)


def take_lock(destination):
    """the profile's import lock, held until free_lock (the system lets go of it if this ends first); the file stays.
    POSIX: flock, as the game's; Windows: its first byte, msvcrt.locking - the game's _locking"""
    fd = os.open(destination / LOCK, os.O_RDWR | os.O_CREAT | getattr(os, "O_NOFOLLOW", 0) | getattr(os, "O_BINARY", 0), 0o666)
    try:
        if os.name == "nt":
            import msvcrt
            msvcrt.locking(fd, msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError as err:
        os.close(fd)
        if os.name == "nt" or err.errno in (errno.EWOULDBLOCK, errno.EAGAIN, errno.EACCES):
            raise InvalidSave(f"another import into {destination} is running (the game's or this tool's); "
                              "try again once it has finished") from None
        raise
    return fd


def free_lock(fd):
    if os.name == "nt":
        import msvcrt
        try:
            os.lseek(fd, 0, os.SEEK_SET)
            msvcrt.locking(fd, msvcrt.LK_UNLCK, 1)
        except OSError:
            pass
    os.close(fd)


def pending_record(backup, outputs):
    return (json.dumps({"backup": str(backup) if backup else None, "outputs": sorted(outputs)}, indent=2) + "\n").encode("utf-8")


def install(outputs, destination, replace=False):
    destination = destination.resolve()
    destination.mkdir(parents=True, exist_ok=True)
    lock = take_lock(destination)  # (held until every file is in place and the marker gone, or all is undone)
    try:
        return install_locked(outputs, destination, replace)
    finally:
        free_lock(lock)


def install_locked(outputs, destination, replace):
    pending = destination / PENDING
    # (the marker taken first, before the folder is looked at: one import at a time owns it - another
    # finding it there stops - and only that one removes it. Whole, or removed again if it can't be)
    try:
        new_file(pending, pending_record(None, outputs))
    except FileExistsError:
        raise InvalidSave(f"an earlier import into {destination} did not finish, or one is running (see {pending}: "
                          "its backup folder holds the saves it replaced); restore them or check the folder, then "
                          "delete that file") from None
    try:
        # (a link - dangling ones too, which exists() misses - would be replaced, not its target, and can't be backed up as is)
        links = [name for name in outputs if (destination / name).is_symlink()]
        if links:
            raise InvalidSave("destination files are symbolic links: " + ", ".join(links) + "; replace them with plain files first")
        existing = [name for name in outputs if (destination / name).exists()]
        if existing and not replace:
            raise InvalidSave("destination already contains " + ", ".join(existing) + "; use a new folder or --replace (backs up existing files)")
        backup = None
        if existing:
            backup = Path(tempfile.mkdtemp(prefix="vita-backup-" + datetime.now(timezone.utc).strftime("%Y%m%d-%H%M%S-"), dir=destination))
            for name in existing:
                shutil.copy2(destination / name, backup / name)
            # (the marker names it before the first replacement: written whole beside, then put over this
            # import's own marker)
            record = Path(tempfile.mkdtemp(prefix=".vita-import-", dir=destination)) / PENDING
            try:
                new_file(record, pending_record(backup, outputs))
                os.replace(record, pending)
            finally:
                record.unlink(missing_ok=True)
                record.parent.rmdir()
        # (the stage made under the same guard: if it can't be, the marker goes - nothing replaced yet)
        stage = tempfile.mkdtemp(prefix=".vita-import-", dir=destination)
    except BaseException:
        pending.unlink(missing_ok=True)  # (nothing replaced yet)
        raise
    try:
        try:
            for name, text in outputs.items():
                (Path(stage) / name).write_text(text, encoding="utf-8")
            # (restore copies made before anything is replaced, so a rollback only renames)
            if backup:
                for name in existing:
                    shutil.copy2(backup / name, Path(stage) / (name + ".restore"))
        except BaseException:
            pending.unlink(missing_ok=True)  # (nothing replaced yet)
            raise
        written = []
        try:
            for name in outputs:
                src, dst = Path(stage) / name, destination / name
                if name not in existing:
                    # (another import may have put it there since the check: never over it without --replace)
                    try:
                        os.link(src, dst)
                    except FileExistsError:
                        raise InvalidSave(f"{dst} appeared during the import; nothing of it was kept")
                    except OSError:  # (no hard links here: the staged file renamed to it only where nothing is - whole or not at all)
                        try:
                            rename_new(src, dst)
                        except FileExistsError:
                            raise InvalidSave(f"{dst} appeared during the import; nothing of it was kept")
                        except OSError as err:
                            raise InvalidSave(f"{dst} can't be made here without the risk of replacing another file ({err}); "
                                              "import into a folder on another disk") from None
                else:
                    src.replace(dst)
                written.append(name)
        except (OSError, InvalidSave):
            failed = []
            for name in written:  # (each on its own: one failure doesn't stop the others)
                try:
                    if name in existing:
                        (Path(stage) / (name + ".restore")).replace(destination / name)
                    else:
                        (destination / name).unlink()
                except OSError as err:
                    failed.append(f"{destination / name} ({err})")
            if failed:
                print("Could not restore " + "; ".join(failed) + (f". The previous saves are in {backup}" if backup else "")
                      + f"; {pending} stays until they are put back", file=sys.stderr)
            else:
                pending.unlink()
            raise
        # (every file in place: the import done - the marker goes now, before the stage's removal can fail; one that
        # can't go is told, not called a failed import)
        try:
            pending.unlink()
        except OSError as err:
            print(f"The saves are imported, but {pending} could not be removed ({err}); delete it before the next import",
                  file=sys.stderr)
    finally:
        try:
            shutil.rmtree(stage)
        except OSError as err:  # (a leftover of its own: the import's outcome stands)
            print(f"The import's staging folder {stage} could not be removed ({err}); it can be deleted", file=sys.stderr)
    return backup


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Vita export folder containing PCSG folders, one game's PCSG folder, or the folder of iOS saves")
    parser.add_argument("--game", choices=TITLES, required=True)
    parser.add_argument("--output", type=Path, required=True, help="destination profile or a new staging folder")
    parser.add_argument("--replace", action="store_true", help="replace destination files after making a backup")
    parser.add_argument("--dry-run", action="store_true", help="validate and list outputs without writing anything")
    args = parser.parse_args()
    try:
        outputs, notes = convert(args.source, args.game)
        for note in notes:
            print(note, file=sys.stderr)
        if not args.dry_run:
            source = resolve(args.source, args.game).resolve()
            dest = args.output.resolve()
            if dest == source or source in dest.parents:
                raise InvalidSave("choose an output folder outside the source export")
            backup = install(outputs, args.output, args.replace)
            if backup:
                print("Previous saves backed up to", backup)
        print(("Validated" if args.dry_run else "Imported") + f" {args.game}: " + ", ".join(outputs))
        print("Destination:", args.output.resolve())
    except (OSError, ValueError, KeyError, TypeError, AttributeError, struct.error, binascii.Error) as err:  # (malformed input too)
        parser.exit(1, f"Import failed: {err}\n")


if __name__ == "__main__":
    main()
