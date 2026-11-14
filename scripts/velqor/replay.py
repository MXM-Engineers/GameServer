import argparse
import glob
import hashlib
import math
import os
import shutil
import struct
import subprocess
import sys
import xml.etree.ElementTree as ET

from .common import BUILD, REPO, ensure_dir, iter_ndjson, read_json, write_json
from .compare import build_report

MAP_INDEX = 160000094
WALL_NAME = "PvP_Death_NM_Wall04_GuardrailMob"
GATE_PREFIX = "PvP_StartDelay_Gate_01"
GATE_DOC = 110040546
GEOMETRY_TOLERANCE = 1.0
ACTION_DYNAMIC_NORMAL_STAND = 161
ACTION_DYNAMIC_OPEN = 158
TARGET_CAPACITY = 10
RAW_TOLERANCE = 25.0
STEP_NS = 1000000000
STEP_DIVISOR = 60
RNG_LEGACY_STATE = 2654435769
LEGACY_INPUT_EVENTS = ("input_move", "cast_request", "jump_request", "tag_request")
EXACT_EVENTS = ("input_queued", "replay_frame", "replay_bot_input", "replay_dynamic",
                "replay_scene")
INPUT_KINDS = ("Movement", "Rotation", "Action", "Jump", "Tag", "Cast")
ARTIFACTS = ("manifest.xml", "server_candidate.ndjson", "report.json", "replay_meta.json")
COPIED = ("controller.ndjson", "inputs.json", "run_meta.json")
GAMEDATA_LEVEL = os.path.join(REPO, "gamedata", "Design", "Level", "PVP", "PVP_DeathMatch")


class ReplayError(Exception):
    pass


def fail(message):
    raise ReplayError(message)


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        while True:
            chunk = handle.read(1024 * 1024)
            if not chunk:
                break
            digest.update(chunk)
    return digest.hexdigest()


def f32(value):
    return struct.unpack("<f", struct.pack("<f", float(value)))[0]


def mxm_yaw_to_world(yaw):
    return f32(-f32(yaw) - math.pi / 2.0)


def fmt_f(value):
    number = float(value)
    if not math.isfinite(number):
        fail("non-finite float value %r" % (value,))
    return repr(number)


def fmt_i(value):
    if isinstance(value, bool):
        fail("boolean where integer expected")
    try:
        number = int(value)
    except (TypeError, ValueError):
        fail("integer expected, found %r" % (value,))
    if float(number) != float(value):
        fail("non-integral integer field %r" % (value,))
    return str(number)


def need(record, key, context):
    if key not in record or record[key] is None:
        fail("%s: missing required field '%s'" % (context, key))
    return record[key]


def need_int(record, key, context):
    value = need(record, key, context)
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        fail("%s: field '%s' is not numeric (%r)" % (context, key, value))
    if float(value) != float(int(value)):
        fail("%s: field '%s' is not integral (%r)" % (context, key, value))
    return int(value)


def need_float(record, key, context):
    value = need(record, key, context)
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        fail("%s: field '%s' is not numeric (%r)" % (context, key, value))
    number = float(value)
    if not math.isfinite(number):
        fail("%s: field '%s' is not finite" % (context, key))
    return number


def need_vec(record, key, count, context):
    value = need(record, key, context)
    if not isinstance(value, (list, tuple)) or len(value) < count:
        fail("%s: field '%s' must be a %d-vector" % (context, key, count))
    out = []
    for item in value[:count]:
        if isinstance(item, bool) or not isinstance(item, (int, float)):
            fail("%s: field '%s' has a non-numeric component" % (context, key))
        number = float(item)
        if not math.isfinite(number):
            fail("%s: field '%s' has a non-finite component" % (context, key))
        out.append(number)
    return out


def load_capture(capture_dir):
    if not os.path.isdir(capture_dir):
        fail("capture directory not found: %s" % capture_dir)
    client_files = sorted(glob.glob(os.path.join(capture_dir, "client_*.ndjson")))
    server_files = sorted(glob.glob(os.path.join(capture_dir, "server_*.ndjson")))
    controller_path = os.path.join(capture_dir, "controller.ndjson")
    inputs_path = os.path.join(capture_dir, "inputs.json")
    meta_path = os.path.join(capture_dir, "run_meta.json")
    if not client_files:
        fail("capture has no client_*.ndjson: %s" % capture_dir)
    if not server_files:
        fail("capture has no server_*.ndjson: %s" % capture_dir)
    if not os.path.exists(controller_path):
        fail("capture has no controller.ndjson: %s" % capture_dir)
    if not os.path.exists(inputs_path):
        fail("capture has no inputs.json: %s" % capture_dir)
    client = []
    for path in client_files:
        client.extend(list(iter_ndjson(path)))
    server = []
    for path in server_files:
        server.extend(list(iter_ndjson(path)))
    for record in server:
        if record.get("event") == "__malformed__":
            fail("malformed server NDJSON record in capture")
    for record in client:
        if record.get("event") == "__malformed__":
            fail("malformed client NDJSON record in capture")
    meta = read_json(meta_path, {}) or {}
    paths = {
        "client": client_files,
        "server": server_files,
        "controller": controller_path,
        "inputs": inputs_path,
        "meta": meta_path if os.path.exists(meta_path) else None,
    }
    return {
        "dir": os.path.abspath(capture_dir),
        "paths": paths,
        "client": client,
        "server": server,
        "meta": meta,
    }


def load_gamedata():
    area_path = os.path.join(GAMEDATA_LEVEL, "Area.xml")
    spawn_path = os.path.join(GAMEDATA_LEVEL, "Spawn.xml")
    if not os.path.exists(area_path) or not os.path.exists(spawn_path):
        fail("gamedata level documents missing under %s" % GAMEDATA_LEVEL)
    areas = []
    seen = set()
    for element in ET.parse(area_path).getroot().iter("_AreaList"):
        raw = element.get("dwID")
        if raw is None:
            continue
        area_id = int(raw)
        if area_id in seen:
            fail("duplicate gamedata area id %d" % area_id)
        seen.add(area_id)
        areas.append({
            "id": area_id,
            "pos": (float(element.get("kTranslate_x")), float(element.get("kTranslate_y")),
                    float(element.get("kTranslate_z"))),
        })
    gates = []
    for element in ET.parse(spawn_path).getroot().iter("_SpawnList"):
        if element.get("dwDoc") != str(GATE_DOC):
            continue
        gates.append({
            "local_id": int(element.get("dwID")),
            "pos": (float(element.get("kTranslate_x")), float(element.get("kTranslate_y")),
                    float(element.get("kTranslate_z"))),
        })
    if not gates:
        fail("gatedata spawn document has no gate dynamic entries")
    return {"areas": areas, "gates": gates}


def distance(a, b):
    return math.sqrt(sum((a[i] - b[i]) ** 2 for i in range(3)))


def nearest(candidates, position):
    hits = [(distance(entry["pos"], position), entry) for entry in candidates
            if distance(entry["pos"], position) <= GEOMETRY_TOLERANCE]
    return hits


def infer_scene(client_records, gamedata, context):
    names = {}
    poses = {}
    shapes = {}
    actor_flags = {}
    for record in client_records:
        event = record.get("event")
        if event == "scene_actor_desc":
            actor_id = record.get("actor_id")
            if actor_id is None:
                continue
            names[actor_id] = record.get("name") or ""
            actor_flags[actor_id] = need_int(record, "flags", context)
        elif event == "scene_pose":
            actor_id = record.get("actor_id")
            kind = record.get("kind")
            translation = record.get("translation")
            if actor_id is None or kind is None or not isinstance(translation, (list, tuple)):
                continue
            poses[(actor_id, kind)] = translation
        elif event == "scene_shape":
            actor_id = record.get("actor_id")
            if actor_id is None:
                continue
            shapes.setdefault(actor_id, []).append(record)
    wall_actors = sorted(actor_id for actor_id, name in names.items() if name == WALL_NAME)
    if not wall_actors:
        fail("%s: native scene has no %s actor" % (context, WALL_NAME))
    matched = {}
    for actor_id in wall_actors:
        pose = poses.get((actor_id, "actor_global"))
        if pose is None or len(pose) < 3:
            fail("%s: wall actor %s has no actor_global pose" % (context, actor_id))
        position = (float(pose[0]), float(pose[1]), float(pose[2]))
        hits = nearest(gamedata["areas"], position)
        if len(hits) != 1:
            fail("%s: wall actor %s matches %d gamedata areas (need exactly 1)"
                 % (context, actor_id, len(hits)))
        area_id = hits[0][1]["id"]
        if area_id in matched:
            fail("%s: wall area %d claimed by actors %s and %s"
                 % (context, area_id, matched[area_id], actor_id))
        matched[area_id] = actor_id
    wall_order = [area["id"] for area in gamedata["areas"] if area["id"] in matched]
    gate_actors = sorted(actor_id for actor_id, name in names.items()
                         if name.startswith(GATE_PREFIX))
    if not gate_actors:
        fail("%s: native scene has no %s actor" % (context, GATE_PREFIX))
    gate_shapes = {}
    for actor_id in gate_actors:
        pose = poses.get((actor_id, "actor_global"))
        if pose is None or len(pose) < 3:
            fail("%s: gate actor %s has no actor_global pose" % (context, actor_id))
        position = (float(pose[0]), float(pose[1]), float(pose[2]))
        hits = nearest(gamedata["gates"], position)
        if len(hits) != 1:
            fail("%s: gate actor %s matches %d gamedata dynamic gates (need exactly 1)"
                 % (context, actor_id, len(hits)))
        local_id = hits[0][1]["local_id"]
        gate_shapes.setdefault(local_id, []).extend(
            (shape, bool(actor_flags[actor_id] & 1)) for shape in shapes.get(actor_id, []))
    gates = []
    for entry in gamedata["gates"]:
        local_id = entry["local_id"]
        recorded = gate_shapes.get(local_id)
        if not recorded:
            fail("%s: no recorded scene shapes for gate local_id %d" % (context, local_id))
        enabled_states = set()
        for shape, actor_disabled in recorded:
            if shape.get("disabled") not in (0, False, 1, True):
                fail("%s: gate local_id %d has no collision state" % (context, local_id))
            if shape.get("dynamic") not in (1, True):
                fail("%s: gate local_id %d is not a dynamic body in the recorded scene"
                     % (context, local_id))
            enabled_states.add(not actor_disabled and not bool(shape["disabled"]))
        if len(enabled_states) != 1:
            fail("%s: gate local_id %d has mixed actor collision states" % (context, local_id))
        enabled = enabled_states.pop()
        gates.append({"local_id": local_id,
                      "action": ACTION_DYNAMIC_NORMAL_STAND if enabled else ACTION_DYNAMIC_OPEN})
    return {"walls": wall_order, "gates": gates,
            "wall_actors": wall_actors, "gate_actors": gate_actors,
            "wall_source": "native client scene_actor_desc scene_pose actor_global "
                           "matched to gamedata Area.xml",
            "gate_source": "native client scene shape state matched to gamedata "
                           "Spawn.xml dynamic gate entries"}


def exact_scene(server_records, identity, gamedata, context):
    records = [record for record in server_records
               if record.get("event") == "replay_scene"
               and record.get("game_id") == identity["game_id"]]
    if len(records) != 1:
        fail("%s: exact capture needs exactly one replay_scene record, found %d"
             % (context, len(records)))
    raw_walls = records[0].get("walls")
    if not isinstance(raw_walls, (list, tuple)) or not raw_walls:
        fail("%s: replay_scene walls must be a non-empty list" % context)
    known = {area["id"] for area in gamedata["areas"]}
    selected = set()
    for raw in raw_walls:
        area_id = need_int({"area_id": raw}, "area_id", context)
        if area_id not in known:
            fail("%s: replay_scene wall area_id %d is not in gamedata Area.xml"
                 % (context, area_id))
        selected.add(area_id)
    ordered = [area["id"] for area in gamedata["areas"] if area["id"] in selected]
    gates = [{"local_id": gate["local_id"], "action": ACTION_DYNAMIC_NORMAL_STAND}
             for gate in gamedata["gates"]]
    return {"walls": ordered, "gates": gates,
            "wall_source": "exact replay_scene Record walls",
            "gate_source": "gamedata Spawn.xml dynamic gate defaults"}


def detect_timing_mode(server_records):
    known_input_prefix = ("input_move", "input_timeline_begin", "input_catchup", "input_queued")
    known_requests = ("cast_request", "jump_request", "tag_request")
    for record in server_records:
        event = record.get("event") or ""
        if event.startswith("input_") and event not in known_input_prefix:
            fail("unrecognized input record '%s' in capture" % event)
        if event.endswith("_request") and event not in known_requests:
            fail("unrecognized input request '%s' in capture" % event)
    exact_present = any(record.get("event") in EXACT_EVENTS for record in server_records)
    if exact_present:
        return "exact"
    return "legacy-derived"


def classify_identity(server_records, run_id, context):
    joins = [record for record in server_records if record.get("event") == "player_join"]
    if not joins:
        fail("%s: no player_join record" % context)
    for join in joins:
        observed = join.get("run_id")
        if run_id is not None and observed != run_id:
            fail("%s: player_join run_id %r does not match capture run_id %r"
                 % (context, observed, run_id))
    joins.sort(key=lambda record: need_int(record, "player_index", context))
    indexes = [join["player_index"] for join in joins]
    if indexes != list(range(len(joins))):
        fail("%s: player indexes are not contiguous from 0: %r" % (context, indexes))
    uids = set()
    for join in joins:
        main_uid = need_int(join, "master_uid", context)
        sub_uid = need_int(join, "sub_uid", context)
        for uid in (main_uid, sub_uid):
            if uid in uids:
                fail("%s: duplicate original actor uid %d across joins" % (context, uid))
            uids.add(uid)
        need_int(join, "main_class", context)
        need_int(join, "sub_class", context)
        team = need_int(join, "team", context)
        if team not in (0, 1):
            fail("%s: player %d has invalid team %d" % (context, join["player_index"], team))
    humans = [join for join in joins if join.get("is_bot") in (0, False)]
    if len(humans) != 1:
        fail("%s: owner identity needs exactly one human join, found %d"
             % (context, len(humans)))
    game_ids = {join.get("game_id") for join in joins}
    if len(game_ids) != 1 or None in game_ids:
        fail("%s: player_join game_id is missing or inconsistent" % context)
    return {"joins": joins, "owner_index": humans[0]["player_index"],
            "game_id": int(next(iter(game_ids))), "uids": uids}


def classify_instance(server_records, game_id, context):
    inits = [record for record in server_records
             if record.get("event") == "instance_init" and record.get("game_id") == game_id]
    if not inits:
        fail("%s: no instance_init record for game_id %d" % (context, game_id))
    inits.sort(key=lambda record: record.get("seq") or 0)
    map_index = need_int(inits[0], "map_index", context)
    if map_index != MAP_INDEX:
        fail("%s: capture map_index %d is not the supported PVP_DeathMatch map %d"
             % (context, map_index, MAP_INDEX))
    return {"map_index": map_index, "record": inits[0]}


def owner_posts(server_records, owner_index, context):
    posts = []
    for record in server_records:
        if record.get("event") != "post_sim":
            continue
        if record.get("player_index") != owner_index:
            continue
        need_vec(record, "pos_server", 3, context)
        need_vec(record, "vel", 3, context)
        need_vec(record, "rot", 3, context)
        need_int(record, "update_seq", context)
        need_int(record, "master_slot", context)
        need_int(record, "controller_id", context)
        need(record, "qpc_ns", context)
        posts.append(record)
    posts.sort(key=lambda record: (record["update_seq"], record.get("seq") or 0))
    if not posts:
        fail("%s: capture has no owner post_sim records" % context)
    sequences = [record["update_seq"] for record in posts]
    if len(set(sequences)) != len(sequences):
        fail("%s: duplicate owner update_seq in captured frames" % context)
    if sequences != list(range(sequences[0], sequences[0] + len(sequences))):
        fail("%s: captured owner update_seq values are not contiguous" % context)
    return posts


def posts_by_frame(server_records, context):
    grouped = {}
    for record in server_records:
        if record.get("event") != "post_sim":
            continue
        sequence = need_int(record, "update_seq", context)
        need_int(record, "player_index", context)
        need_vec(record, "pos_server", 3, context)
        need_vec(record, "vel", 3, context)
        need_int(record, "master_slot", context)
        need(record, "qpc_ns", context)
        grouped.setdefault(sequence, []).append(record)
    return grouped


def physics_by_frame(server_records, grouped_posts, context):
    physics = [record for record in server_records if record.get("event") == "physics_move"]
    for record in physics:
        need_int(record, "controller_id", context)
        need_vec(record, "center_before", 3, context)
        need_float(record, "feet_offset", context)
        need_float(record, "dt", context)
        need(record, "qpc_ns", context)
        if record.get("seq") is None:
            fail("%s: physics_move without seq" % context)
    physics.sort(key=lambda record: record["seq"])
    post_bounds = []
    for sequence in sorted(grouped_posts):
        seqs = [record["seq"] for record in grouped_posts[sequence] if record.get("seq") is not None]
        if not seqs:
            fail("%s: frame %d post_sim without seq" % (context, sequence))
        post_bounds.append((sequence, min(seqs), max(seqs)))
    out = {}
    consumed = set()
    for position, (sequence, first_post, _last_post) in enumerate(post_bounds):
        lower = post_bounds[position - 1][2] if position else -1
        selected = [record for record in physics if lower < record["seq"] < first_post]
        if not selected:
            fail("%s: frame %d has no physics_move evidence" % (context, sequence))
        for record in selected:
            consumed.add(id(record))
        out[sequence] = selected
    orphans = [record for record in physics if id(record) not in consumed]
    if orphans:
        fail("%s: %d physics_move records fall outside captured update frames"
             % (context, len(orphans)))
    return out


def derive_players(joins, owner_records, physics_frames, owner_index, context):
    grouped = posts_by_frame(owner_records, context)
    physics = [record for frame in physics_frames.values() for record in frame]
    by_controller = {}
    for record in physics:
        by_controller.setdefault(record["controller_id"], []).append(record)
    players = []
    for join in joins:
        index = join["player_index"]
        first = grouped.get(1, [])
        own = [record for record in first if record.get("player_index") == index]
        if len(own) != 1:
            fail("%s: player %d has %d post_sim records on the first frame (need 1)"
                 % (context, index, len(own)))
        post = own[0]
        controller = need_int(post, "controller_id", context)
        candidates = by_controller.get(controller)
        if not candidates:
            fail("%s: player %d controller %d has no physics_move record"
                 % (context, index, controller))
        first_physics = min(candidates, key=lambda record: record["seq"])
        center = need_vec(first_physics, "center_before", 3, context)
        offset = need_float(first_physics, "feet_offset", context)
        feet = [center[0], center[1], center[2] - offset]
        rot = need_vec(post, "rot", 3, context)
        if need_int(post, "actor_uid", context) != join["master_uid"]:
            fail("%s: player %d active actor uid on first frame does not match join master_uid"
                 % (context, index))
        if need_int(post, "master_slot", context) != 0:
            fail("%s: player %d first-frame master_slot is not 0" % (context, index))
        players.append({
            "index": index,
            "main_uid": join["master_uid"],
            "sub_uid": join["sub_uid"],
            "main_class": join["main_class"],
            "sub_class": join["sub_class"],
            "team": join["team"],
            "pos": feet,
            "yaw": rot[2],
            "spawn_controller_id": controller,
            "spawn_source": "first physics_move center_before minus feet_offset",
        })
    return players


def timeline_begin(server_records, owner_index, main_uid, context):
    begins = [record for record in server_records
              if record.get("event") == "input_timeline_begin"
              and record.get("player_index") == owner_index]
    if len(begins) != 1:
        fail("%s: expected exactly one owner input_timeline_begin, found %d"
             % (context, len(begins)))
    begin = begins[0]
    if need_int(begin, "actor_uid", context) != main_uid:
        fail("%s: input_timeline_begin actor_uid is not the main character uid" % context)
    if begin.get("qpc_ns") is None:
        fail("%s: input_timeline_begin has no qpc_ns" % context)
    return {"record": begin, "qpc_ns": int(begin["qpc_ns"]),
            "server_t": need_float(begin, "server_t", context)}


def calibrated_server_t(calibration, qpc_ns, context):
    received = calibration["server_t"] + (int(qpc_ns) - calibration["qpc_ns"]) / STEP_NS
    if received < calibration["server_t"]:
        fail("%s: input qpc precedes the input timeline begin calibration" % context)
    return received


def input_common(record, context):
    return {
        "client_t": 0.0,
        "dx": None, "dy": None, "speed": 0.0,
        "mx": 0.0, "my": 0.0, "mz": 0.0,
        "upper_yaw": 0.0, "upper_pitch": 0.0, "body_yaw": 0.0,
        "action": -1, "action_param1": 0, "action_param2": 0,
        "jump_dx": 0.0, "jump_dy": 0.0, "jump_yaw": 0.0,
        "skill_id": -1, "cast_x": 0.0, "cast_y": 0.0, "cast_z": 0.0,
        "targets": [], "variant_index": None,
    }


def optional_float(record, key, default, context):
    value = record.get(key)
    if value is None:
        return default
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        fail("%s: field '%s' is not numeric" % (context, key))
    number = float(value)
    if not math.isfinite(number):
        fail("%s: field '%s' is not finite" % (context, key))
    return number


def build_legacy_inputs(server_records, identity, calibration, players, context):
    owner_index = identity["owner_index"]
    owner = [player for player in players if player["index"] == owner_index][0]
    owned = {owner["main_uid"], owner["sub_uid"]}
    known_uids = identity["uids"]
    admitted = owner["main_uid"]
    other_uid = owner["sub_uid"]
    inputs = []
    rejected = {"jump_not_accepted": 0, "tag_not_admitted": 0}
    for record in server_records:
        event = record.get("event")
        if event not in LEGACY_INPUT_EVENTS:
            continue
        if record.get("seq") is None:
            fail("%s: %s record without seq" % (context, event))
        if record.get("player_index") != owner_index:
            fail("%s: %s record belongs to non-owner player %r; only the owner has a "
                 "replayable timeline" % (context, event, record.get("player_index")))
        actor_uid = need_int(record, "actor_uid", context)
        if actor_uid not in owned:
            fail("%s: %s actor_uid %d is not an owner character" % (context, event, actor_uid))
        item = input_common(record, context)
        item["received_t"] = calibrated_server_t(
            calibration, need(record, "qpc_ns", context), context)
        item["seq"] = int(record["seq"])
        if event == "input_move":
            direction = need_vec(record, "dir_client", 2, context)
            rotation = need_vec(record, "rot_client", 3, context)
            item.update({
                "kind": "Movement",
                "actor_uid": actor_uid,
                "client_t": need_float(record, "client_t", context),
                "dx": direction[0], "dy": direction[1],
                "speed": need_float(record, "speed_client", context),
                "upper_yaw": rotation[0], "upper_pitch": rotation[1],
                "body_yaw": rotation[2],
                "action": need_int(record, "action", context),
            })
        elif event == "cast_request":
            direction = need_vec(record, "dir_client", 2, context)
            rotation = need_vec(record, "rot_client", 3, context)
            position = need_vec(record, "cast_pos", 3, context)
            raw_targets = record.get("targets") or []
            if not isinstance(raw_targets, (list, tuple)):
                fail("%s: cast_request targets is not a list" % context)
            targets = []
            for target in raw_targets:
                uid = need_int({"uid": target}, "uid", context)
                if uid not in known_uids:
                    fail("%s: cast target uid %d is not an original player actor uid"
                         % (context, uid))
                targets.append(uid)
            if len(targets) > TARGET_CAPACITY:
                fail("%s: cast_request has %d targets above World capacity %d"
                     % (context, len(targets), TARGET_CAPACITY))
            item.update({
                "kind": "Cast",
                "actor_uid": actor_uid,
                "client_t": need_float(record, "client_t", context),
                "dx": direction[0], "dy": direction[1],
                "speed": need_float(record, "speed_client", context),
                "upper_yaw": rotation[0], "upper_pitch": rotation[1],
                "body_yaw": rotation[2],
                "skill_id": need_int(record, "skill_id", context),
                "cast_x": position[0], "cast_y": position[1], "cast_z": position[2],
                "targets": targets,
            })
        elif event == "jump_request":
            if need_int(record, "accepted", context) != 1:
                rejected["jump_not_accepted"] += 1
                continue
            direction = need_vec(record, "move_dir", 2, context)
            rotate = need_float(record, "rotate", context)
            item.update({
                "kind": "Jump",
                "actor_uid": actor_uid,
                "jump_dx": direction[0], "jump_dy": direction[1],
                "jump_yaw": mxm_yaw_to_world(rotate),
                "client_t": 0.0,
            })
        else:
            if need_int(record, "tag", context) != 1:
                fail("%s: tag_request tag value is not 1" % context)
            if actor_uid != admitted:
                rejected["tag_not_admitted"] += 1
                continue
            admitted, other_uid = other_uid, admitted
            item.update({"kind": "Tag", "actor_uid": actor_uid, "client_t": 0.0})
        if item["kind"] == "Jump" or item["kind"] == "Tag":
            item["client_t"] = 0.0
        inputs.append(item)
    return inputs, rejected


def exact_frame_records(server_records, context):
    frames = [record for record in server_records if record.get("event") == "replay_frame"]
    if not frames:
        fail("%s: exact timing mode needs replay_frame records" % context)
    for record in frames:
        if record.get("seq") is None:
            fail("%s: replay_frame without seq" % context)
        need_int(record, "update_seq", context)
        need_int(record, "local_time_ns", context)
        need_float(record, "server_t", context)
    frames.sort(key=lambda record: record["seq"])
    sequences = [record["update_seq"] for record in frames]
    if sequences != list(range(sequences[0], sequences[0] + len(sequences))):
        fail("%s: replay_frame update_seq values are not contiguous" % context)
    frame_sequences = set(sequences)
    bot_inputs = [record for record in server_records if record.get("event") == "replay_bot_input"]
    for record in bot_inputs:
        if record.get("seq") is None:
            fail("%s: replay_bot_input without seq" % context)
    grouped = {}
    bounds = [record["seq"] for record in frames] + [None]
    for record in bot_inputs:
        attached = None
        for position, seq in enumerate(bounds[:-1]):
            upper = bounds[position + 1]
            if record["seq"] >= seq and (upper is None or record["seq"] < upper):
                attached = frames[position]["update_seq"]
                break
        if attached is None:
            fail("%s: replay_bot_input seq %d precedes the first replay_frame"
                 % (context, record["seq"]))
        grouped.setdefault(attached, []).append(record)
    dynamics = [record for record in server_records if record.get("event") == "replay_dynamic"]
    dynamic_grouped = {}
    for record in dynamics:
        sequence = need_int(record, "update_seq", context)
        need_int(record, "local_id", context)
        need_int(record, "action", context)
        if sequence == 0:
            sequence = sequences[0]
        if sequence not in frame_sequences:
            fail("%s: replay_dynamic update_seq %d has no replay_frame" % (context, sequence))
        dynamic_grouped.setdefault(sequence, []).append(record)
    return ({record["update_seq"]: record for record in frames}, grouped, dynamic_grouped)


def build_exact_inputs(server_records, identity, context):
    queued = [record for record in server_records if record.get("event") == "input_queued"]
    if not queued:
        fail("%s: exact timing mode needs input_queued records" % context)
    known_uids = identity["uids"]
    inputs = []
    for record in queued:
        if record.get("seq") is None:
            fail("%s: input_queued without seq" % context)
        if need_int(record, "player_index", context) != identity["owner_index"]:
            fail("%s: input_queued belongs to a non-owner player; only the owner has a "
                 "replayable timeline" % context)
        actor_uid = need_int(record, "actor_uid", context)
        if actor_uid not in known_uids:
            fail("%s: input_queued actor_uid %d is not an original manifest actor"
                 % (context, actor_uid))
        kind = need(record, "kind", context)
        if kind not in INPUT_KINDS:
            fail("%s: input_queued has unknown kind %r" % (context, kind))
        timestamped = need_int(record, "timestamped", context)
        expected_timestamped = 1 if kind in ("Movement", "Cast") else 0
        if timestamped != expected_timestamped:
            fail("%s: input_queued kind %s has timestamped=%d, expected %d"
                 % (context, kind, timestamped, expected_timestamped))
        item = {
            "kind": kind,
            "actor_uid": actor_uid,
            "received_t": need_float(record, "received_t", context),
            "client_t": need_float(record, "client_t", context),
            "dx": need_float(record, "dx", context),
            "dy": need_float(record, "dy", context),
            "speed": need_float(record, "speed", context),
            "mx": optional_float(record, "mx", 0.0, context),
            "my": optional_float(record, "my", 0.0, context),
            "mz": optional_float(record, "mz", 0.0, context),
            "upper_yaw": need_float(record, "upper_yaw", context),
            "upper_pitch": need_float(record, "upper_pitch", context),
            "body_yaw": need_float(record, "body_yaw", context),
            "action": need_int(record, "action", context),
            "action_param1": need_int(record, "action_param1", context),
            "action_param2": need_int(record, "action_param2", context),
            "jump_dx": need_float(record, "jump_dx", context),
            "jump_dy": need_float(record, "jump_dy", context),
            "jump_yaw": need_float(record, "jump_yaw", context),
            "skill_id": need_int(record, "skill_id", context),
            "cast_x": need_float(record, "cast_x", context),
            "cast_y": need_float(record, "cast_y", context),
            "cast_z": need_float(record, "cast_z", context),
        }
        item["targets"] = cast_targets(record, known_uids, context)
        if "variant_index" in record and record["variant_index"] is not None:
            item["variant_index"] = need_int(record, "variant_index", context)
        inputs.append(item)
    return inputs


def cast_targets(record, known_uids, context):
    raw_targets = record.get("targets")
    if raw_targets is None:
        return []
    if not isinstance(raw_targets, (list, tuple)):
        fail("%s: targets is not a list" % context)
    targets = []
    for target in raw_targets:
        uid = need_int({"uid": target}, "uid", context)
        if uid not in known_uids:
            fail("%s: target uid %d is not an original manifest actor" % (context, uid))
        targets.append(uid)
    if len(targets) > TARGET_CAPACITY:
        fail("%s: %d targets above World capacity %d"
             % (context, len(targets), TARGET_CAPACITY))
    return targets


def bot_input_values(record, known_uids, context):
    def optional_int(key, default):
        value = record.get(key)
        if value is None:
            return default
        return need_int(record, key, context)

    return {
        "player_index": need_int(record, "player_index", context),
        "dx": optional_float(record, "dx", 0.0, context),
        "dy": optional_float(record, "dy", 0.0, context),
        "speed": optional_float(record, "speed", 0.0, context),
        "mx": optional_float(record, "mx", 0.0, context),
        "my": optional_float(record, "my", 0.0, context),
        "mz": optional_float(record, "mz", 0.0, context),
        "upper_yaw": optional_float(record, "upper_yaw", 0.0, context),
        "upper_pitch": optional_float(record, "upper_pitch", 0.0, context),
        "body_yaw": optional_float(record, "body_yaw", 0.0, context),
        "action": optional_int("action", -1),
        "action_param1": optional_int("action_param1", 0),
        "action_param2": optional_int("action_param2", 0),
        "jump_dx": optional_float(record, "jump_dx", 0.0, context),
        "jump_dy": optional_float(record, "jump_dy", 0.0, context),
        "jump_yaw": optional_float(record, "jump_yaw", 0.0, context),
        "jump": optional_int("jump", None),
        "tag": optional_int("tag", None),
        "skill_id": optional_int("skill_id", -1),
        "cast_x": optional_float(record, "cast_x", 0.0, context),
        "cast_y": optional_float(record, "cast_y", 0.0, context),
        "cast_z": optional_float(record, "cast_z", 0.0, context),
        "variant_index": optional_int("variant_index", None),
        "targets": cast_targets(record, known_uids, context),
    }


class ManifestWriter:
    def __init__(self):
        self.root = ET.Element("Replay")
        self.entries = []
        self.order = 0

    def header(self, run_id, game_id, map_index, owner_index, timing_mode, rng_state):
        self.root.set("version", "1")
        self.root.set("run_id", str(run_id))
        self.root.set("game_id", fmt_i(game_id))
        self.root.set("map_index", fmt_i(map_index))
        self.root.set("owner_index", fmt_i(owner_index))
        self.root.set("timing_mode", timing_mode)
        self.root.set("rng_state", fmt_i(rng_state))

    def scene(self, scene):
        node = ET.SubElement(self.root, "Scene")
        for area_id in scene["walls"]:
            ET.SubElement(node, "Wall", {"area_id": fmt_i(area_id)})
        for gate in scene["gates"]:
            ET.SubElement(node, "Gate", {"local_id": fmt_i(gate["local_id"]),
                                         "action": fmt_i(gate["action"])})

    def players(self, players):
        node = ET.SubElement(self.root, "Players")
        for player in players:
            ET.SubElement(node, "Player", {
                "index": fmt_i(player["index"]),
                "main_uid": fmt_i(player["main_uid"]),
                "sub_uid": fmt_i(player["sub_uid"]),
                "main_class": fmt_i(player["main_class"]),
                "sub_class": fmt_i(player["sub_class"]),
                "team": fmt_i(player["team"]),
                "x": fmt_f(player["pos"][0]),
                "y": fmt_f(player["pos"][1]),
                "z": fmt_f(player["pos"][2]),
                "yaw": fmt_f(player["yaw"]),
            })

    def add(self, seq, kind, payload):
        self.entries.append((int(seq), self.order, kind, payload))
        self.order += 1

    def add_begin(self, seq, actor_uid, server_t):
        self.add(seq, "Begin", {"actor_uid": actor_uid, "server_t": server_t})

    def add_input(self, seq, item):
        self.add(seq, "Input", item)

    def add_frame(self, seq, frame):
        self.add(seq, "Frame", frame)

    def render(self):
        records = ET.SubElement(self.root, "Records")
        for _seq, _order, kind, payload in sorted(self.entries, key=lambda entry: entry[:2]):
            if kind == "Begin":
                ET.SubElement(records, "Begin", {
                    "actor_uid": fmt_i(payload["actor_uid"]),
                    "server_t": fmt_f(payload["server_t"]),
                })
            elif kind == "Input":
                attributes = {
                    "actor_uid": fmt_i(payload["actor_uid"]),
                    "kind": payload["kind"],
                    "received_t": fmt_f(payload["received_t"]),
                    "client_t": fmt_f(payload["client_t"]),
                    "dx": fmt_f(payload["dx"] if payload["dx"] is not None else 0.0),
                    "dy": fmt_f(payload["dy"] if payload["dy"] is not None else 0.0),
                    "speed": fmt_f(payload["speed"]),
                    "mx": fmt_f(payload.get("mx", 0.0)),
                    "my": fmt_f(payload.get("my", 0.0)),
                    "mz": fmt_f(payload.get("mz", 0.0)),
                    "upper_yaw": fmt_f(payload["upper_yaw"]),
                    "upper_pitch": fmt_f(payload["upper_pitch"]),
                    "body_yaw": fmt_f(payload["body_yaw"]),
                    "action": fmt_i(payload["action"]),
                    "action_param1": fmt_i(payload["action_param1"]),
                    "action_param2": fmt_i(payload["action_param2"]),
                    "jump_dx": fmt_f(payload["jump_dx"]),
                    "jump_dy": fmt_f(payload["jump_dy"]),
                    "jump_yaw": fmt_f(payload["jump_yaw"]),
                    "skill_id": fmt_i(payload["skill_id"]),
                    "cast_x": fmt_f(payload["cast_x"]),
                    "cast_y": fmt_f(payload["cast_y"]),
                    "cast_z": fmt_f(payload["cast_z"]),
                }
                if payload.get("variant_index") is not None:
                    attributes["variant_index"] = fmt_i(payload["variant_index"])
                node = ET.SubElement(records, "Input", attributes)
                for target in payload["targets"]:
                    ET.SubElement(node, "Target", {"uid": fmt_i(target)})
            else:
                attributes = {
                    "qpc_ns": fmt_i(payload["qpc_ns"]),
                    "update_seq": fmt_i(payload["update_seq"]),
                    "local_time_ns": fmt_i(payload["local_time_ns"]),
                    "server_t": fmt_f(payload["server_t"]),
                }
                if payload.get("rng_state") is not None:
                    attributes["rng_state"] = fmt_i(payload["rng_state"])
                if payload.get("expected_dt") is not None:
                    attributes["expected_dt"] = fmt_f(payload["expected_dt"])
                node = ET.SubElement(records, "Frame", attributes)
                for actor in payload["actors"]:
                    ET.SubElement(node, "Actor", {
                        "player_index": fmt_i(actor["player_index"]),
                        "main_slot": fmt_i(actor["main_slot"]),
                        "x": fmt_f(actor["pos"][0]),
                        "y": fmt_f(actor["pos"][1]),
                        "z": fmt_f(actor["pos"][2]),
                        "vx": fmt_f(actor["vel"][0]),
                        "vy": fmt_f(actor["vel"][1]),
                        "vz": fmt_f(actor["vel"][2]),
                        "grounded": fmt_i(actor["grounded"]),
                    })
                for bot in payload["bots"]:
                    attributes = {
                        "player_index": fmt_i(bot["player_index"]),
                        "dx": fmt_f(bot["dx"]),
                        "dy": fmt_f(bot["dy"]),
                        "speed": fmt_f(bot["speed"]),
                        "mx": fmt_f(bot["mx"]),
                        "my": fmt_f(bot["my"]),
                        "mz": fmt_f(bot["mz"]),
                        "upper_yaw": fmt_f(bot["upper_yaw"]),
                        "upper_pitch": fmt_f(bot["upper_pitch"]),
                        "body_yaw": fmt_f(bot["body_yaw"]),
                        "action": fmt_i(bot["action"]),
                        "action_param1": fmt_i(bot["action_param1"]),
                        "action_param2": fmt_i(bot["action_param2"]),
                        "jump_dx": fmt_f(bot["jump_dx"]),
                        "jump_dy": fmt_f(bot["jump_dy"]),
                        "jump_yaw": fmt_f(bot["jump_yaw"]),
                        "skill_id": fmt_i(bot["skill_id"]),
                        "cast_x": fmt_f(bot["cast_x"]),
                        "cast_y": fmt_f(bot["cast_y"]),
                        "cast_z": fmt_f(bot["cast_z"]),
                    }
                    if bot.get("variant_index") is not None:
                        attributes["variant_index"] = fmt_i(bot["variant_index"])
                    if bot.get("jump") is not None:
                        attributes["jump"] = fmt_i(bot["jump"])
                    if bot.get("tag") is not None:
                        attributes["tag"] = fmt_i(bot["tag"])
                    bot_node = ET.SubElement(node, "BotInput", attributes)
                    for target in bot.get("targets", []):
                        ET.SubElement(bot_node, "Target", {"uid": fmt_i(target)})
                for dynamic in payload.get("dynamics", []):
                    ET.SubElement(node, "Dynamic", {
                        "local_id": fmt_i(dynamic["local_id"]),
                        "action": fmt_i(dynamic["action"]),
                    })
        return ET.tostring(self.root, encoding="utf-8", xml_declaration=True)


def frame_timing(posts, sequences, calibration, owner_index, context):
    first = posts[1][0]
    first_sim = need_float(first, "sim_t", context)
    base_ns = int(round(first_sim * STEP_NS))
    timing = {}
    for sequence in sequences:
        offset = (sequence - sequences[0]) * STEP_NS
        local_time_ns = base_ns + (offset + STEP_DIVISOR // 2) // STEP_DIVISOR
        own = [record for record in posts[sequence] if record.get("player_index") == owner_index]
        if len(own) != 1:
            fail("%s: frame %d has %d owner post_sim records (need 1)"
                 % (context, sequence, len(own)))
        timing[sequence] = {
            "local_time_ns": local_time_ns,
            "qpc_ns": int(own[0]["qpc_ns"]),
            "post_seq": int(own[0]["seq"]),
        }
    return timing


def build_legacy_records(server_records, identity, players, calibration, posts, physics,
                         sequences, timing, context):
    writer = ManifestWriter()
    writer.header(context["run_id"], identity["game_id"], context["map_index"],
                  identity["owner_index"], "legacy-derived", RNG_LEGACY_STATE)
    writer.scene(context["scene"])
    writer.players(players)
    writer.add_begin(int(calibration["record"]["seq"]), calibration["record"]["actor_uid"],
                     calibration["server_t"])
    owner_index = identity["owner_index"]
    for sequence in sequences:
        frame = timing[sequence]
        actors = []
        if sequence > 1:
            previous = posts[sequence - 1]
            for record in sorted(previous, key=lambda item: item["player_index"]):
                if record["player_index"] == owner_index:
                    continue
                actors.append({
                    "player_index": record["player_index"],
                    "main_slot": record["master_slot"],
                    "pos": record["pos_server"],
                    "vel": record["vel"],
                    "grounded": int(record["grounded"]),
                })
            present = {actor["player_index"] for actor in actors}
            missing = [join["player_index"] for join in identity["joins"]
                       if join["player_index"] != owner_index
                       and join["player_index"] not in present]
            if missing:
                fail("%s: frame %d lacks previous-frame environment for players %r"
                     % (context, sequence, missing))
        frame_physics = physics[sequence]
        expected_dt = frame_physics[0]["dt"]
        writer.add_frame(frame["post_seq"], {
            "qpc_ns": frame["qpc_ns"],
            "update_seq": sequence,
            "local_time_ns": frame["local_time_ns"],
            "server_t": calibration["server_t"]
            + (min(record["qpc_ns"] for record in frame_physics)
               - calibration["qpc_ns"]) / STEP_NS,
            "expected_dt": expected_dt,
            "actors": actors,
            "bots": [],
        })
    return writer


def build_exact_records(server_records, identity, players, posts, physics, sequences,
                        exact_frames, bot_inputs, dynamic_inputs, context):
    writer = ManifestWriter()
    first_state = need_int(exact_frames[sequences[0]], "rng_state", context)
    writer.header(context["run_id"], identity["game_id"], context["map_index"],
                  identity["owner_index"], "exact", first_state)
    writer.scene(context["scene"])
    writer.players(players)
    allowed_dynamic = set(context["scene"]["walls"])
    allowed_dynamic |= {gate["local_id"] for gate in context["scene"]["gates"]}
    begins = [record for record in server_records
              if record.get("event") == "input_timeline_begin"
              and record.get("player_index") == identity["owner_index"]]
    if len(begins) != 1:
        fail("%s: exact capture needs exactly one owner input_timeline_begin" % context)
    writer.add_begin(int(begins[0]["seq"]), need_int(begins[0], "actor_uid", context),
                     need_float(begins[0], "server_t", context))
    for sequence in sequences:
        frame = exact_frames[sequence]
        bots = []
        for record in bot_inputs.get(sequence, []):
            bot = bot_input_values(record, identity["uids"], context)
            if bot["player_index"] == identity["owner_index"]:
                fail("%s: replay_bot_input must never target the owner player" % context)
            if need_int(record, "update_seq", context) != sequence:
                fail("%s: replay_bot_input update_seq disagrees with its replay_frame"
                     % context)
            bots.append(bot)
        dynamics = []
        for record in dynamic_inputs.get(sequence, []):
            local_id = need_int(record, "local_id", context)
            if local_id not in allowed_dynamic:
                fail("%s: replay_dynamic local_id %d is not a spawned scene dynamic"
                     % (context, local_id))
            dynamics.append({"local_id": local_id,
                             "action": need_int(record, "action", context)})
        frame_physics = physics.get(sequence) or []
        writer.add_frame(frame["seq"], {
            "qpc_ns": int(timing_qpc(posts, sequence, identity["owner_index"], context)),
            "update_seq": sequence,
            "local_time_ns": need_int(frame, "local_time_ns", context),
            "server_t": need_float(frame, "server_t", context),
            "rng_state": need_int(frame, "rng_state", context),
            "expected_dt": frame_physics[0]["dt"] if frame_physics else None,
            "actors": [],
            "bots": bots,
            "dynamics": dynamics,
        })
    return writer


def timing_qpc(posts, sequence, owner_index, context):
    own = [record for record in posts[sequence] if record.get("player_index") == owner_index]
    if len(own) != 1:
        fail("%s: frame %d has %d owner post_sim records (need 1)"
             % (context, sequence, len(own)))
    return own[0]["qpc_ns"]


def validate_capture_identity(capture, run_id, context):
    for record in capture["server"]:
        if record.get("run_id") is not None and run_id is not None and record["run_id"] != run_id:
            fail("%s: server record run_id %r does not match %r"
                 % (context, record["run_id"], run_id))
    if capture["paths"]["meta"]:
        meta_run = (capture["meta"] or {}).get("run_id")
        if meta_run is not None and run_id is not None and meta_run != run_id:
            fail("%s: run_meta run_id %r does not match %r" % (context, meta_run, run_id))
    for record in capture["client"]:
        if record.get("event") == "hello" and record.get("run_id") is not None:
            if run_id is not None and record["run_id"] != run_id:
                fail("%s: client run_id %r does not match %r"
                     % (context, record["run_id"], run_id))
            break
    inputs_payload = read_json(capture["paths"]["inputs"], {}) or {}
    steps = inputs_payload.get("steps")
    if not isinstance(steps, list):
        fail("%s: inputs.json has no steps list" % context)
    return inputs_payload


def prepare_output(capture_dir, output_dir):
    capture_abs = os.path.abspath(capture_dir)
    output_abs = os.path.abspath(output_dir)
    if output_abs == capture_abs:
        fail("output directory must differ from the capture directory")
    if output_abs.startswith(capture_abs + os.sep):
        fail("output directory must not be inside the capture directory")
    if os.path.exists(output_abs):
        if not os.path.isdir(output_abs):
            fail("output path exists and is not a directory: %s" % output_abs)
        allowed = set(ARTIFACTS) | set(COPIED)
        for name in os.listdir(output_abs):
            if name in allowed or (name.startswith("client_") and name.endswith(".ndjson")):
                continue
            fail("output directory contains unexpected entry %r; refusing to mix artifacts"
                 % name)
    else:
        ensure_dir(output_abs)
    return output_abs


def copy_capture(capture, output_dir):
    expected = {os.path.basename(path) for path in capture["paths"]["client"]}
    copies = list(capture["paths"]["client"])
    copies.extend(capture["paths"][key] for key in ("controller", "inputs", "meta")
                  if capture["paths"][key])
    for path in copies:
        destination = os.path.join(output_dir, os.path.basename(path))
        shutil.copyfile(path, destination)
        if sha256_file(destination) != sha256_file(path):
            fail("copied file %s does not match the capture bytes" % os.path.basename(path))
    copied = {os.path.basename(path)
              for path in glob.glob(os.path.join(output_dir, "client_*.ndjson"))}
    if copied != expected:
        fail("output client files %r do not match capture files %r"
             % (sorted(copied), sorted(expected)))


def run_replayer(replayer, manifest_path, candidate_path, context):
    replayer_path = os.path.abspath(replayer)
    if not os.path.isfile(replayer_path):
        fail("%s: physics replayer not found: %s" % (context, replayer_path))
    command = [replayer_path, manifest_path, candidate_path]
    creationflags = getattr(subprocess, "CREATE_NO_WINDOW", 0) if os.name == "nt" else 0
    try:
        completed = subprocess.run(command, cwd=BUILD, creationflags=creationflags,
                                   stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                   stderr=subprocess.PIPE, shell=False)
    except OSError as exc:
        fail("%s: cannot start physics replayer: %s" % (context, exc))
    stdout = completed.stdout.decode("utf-8", "replace")
    stderr = completed.stderr.decode("utf-8", "replace")
    if completed.returncode != 0:
        fail("%s: physics replayer exited %d\nstdout=%s\nstderr=%s"
             % (context, completed.returncode, stdout[-2000:], stderr[-2000:]))
    if not os.path.exists(candidate_path):
        fail("%s: physics replayer produced no candidate output" % context)
    return {"command": command, "returncode": completed.returncode,
            "stdout": stdout, "stderr": stderr}


def parse_candidate(path, context):
    records = list(iter_ndjson(path))
    if not records:
        fail("%s: candidate NDJSON is empty" % context)
    for record in records:
        if record.get("event") == "__malformed__":
            fail("%s: candidate NDJSON contains a malformed record" % context)
    return records


def validate_candidate(records, manifest, identity, frames, context):
    run_id = manifest["run_id"]
    observed_run = False
    for record in records:
        value = record.get("run_id")
        if value is None:
            continue
        observed_run = True
        if value != run_id:
            fail("%s: candidate record run_id %r does not match manifest run_id %r"
                 % (context, value, run_id))
    if not observed_run:
        fail("%s: candidate trace carries no run_id" % context)
    for record in records:
        if record.get("event") in ("post_sim", "player_join"):
            if record.get("run_id") != run_id:
                fail("%s: candidate %s record lacks the manifest run_id"
                     % (context, record.get("event")))
    inits = [record for record in records if record.get("event") == "instance_init"]
    if not inits:
        fail("%s: candidate has no instance_init record" % context)
    matching = [record for record in inits
                if record.get("map_index") == manifest["map_index"]
                and record.get("game_id") == identity["game_id"]]
    if not matching:
        fail("%s: candidate instance_init does not match map %d game %d"
             % (context, manifest["map_index"], identity["game_id"]))
    joins = [record for record in records if record.get("event") == "player_join"]
    by_index = {}
    for record in joins:
        index = need_int(record, "player_index", context)
        if index in by_index:
            fail("%s: candidate has duplicate player_join for index %r" % (context, index))
        by_index[index] = record
    if sorted(by_index) != sorted(player["index"] for player in manifest["players"]):
        fail("%s: candidate player_join indexes %r do not match manifest players"
             % (context, sorted(by_index)))
    for player in manifest["players"]:
        join = by_index[player["index"]]
        for key in ("main_uid", "sub_uid", "main_class", "sub_class", "team"):
            trace_key = "master_uid" if key == "main_uid" else key
            if join.get(trace_key) != player[key]:
                fail("%s: candidate player %d %s %r does not match manifest %r"
                     % (context, player["index"], trace_key, join.get(trace_key), player[key]))
    humans = [record for record in joins if record.get("is_bot") in (0, False)]
    if len(humans) != 1 or humans[0].get("player_index") != identity["owner_index"]:
        fail("%s: candidate owner identity is not uniquely the manifest owner" % context)
    owner_posts = {}
    for record in records:
        if record.get("event") != "post_sim":
            continue
        if record.get("player_index") != identity["owner_index"]:
            continue
        sequence = need_int(record, "update_seq", context)
        need_int(record, "master_slot", context)
        need_int(record, "actor_uid", context)
        if sequence in owner_posts:
            fail("%s: candidate has duplicate owner post_sim for update_seq %r"
                 % (context, sequence))
        need_vec(record, "pos_server", 3, context)
        owner_posts[sequence] = record
    expected = [frame["update_seq"] for frame in frames]
    if sorted(owner_posts) != expected:
        missing = [sequence for sequence in expected if sequence not in owner_posts]
        extra = [sequence for sequence in owner_posts if sequence not in expected]
        fail("%s: candidate owner post_sim frames mismatch (missing=%d extra=%d)"
             % (context, len(missing), len(extra)))
    owned = {player["main_uid"] for player in manifest["players"]
             if player["index"] == identity["owner_index"]}
    owned |= {player["sub_uid"] for player in manifest["players"]
              if player["index"] == identity["owner_index"]}
    for frame in frames:
        record = owner_posts[frame["update_seq"]]
        if record.get("qpc_ns") != frame["qpc_ns"]:
            fail("%s: candidate frame %d qpc_ns %r does not match manifest %r"
                 % (context, frame["update_seq"], record.get("qpc_ns"), frame["qpc_ns"]))
        uid = record.get("actor_uid")
        if uid not in owned:
            fail("%s: candidate frame %d actor_uid %r is not an owner character"
                 % (context, frame["update_seq"], uid))
    return owner_posts


def reproduction_error(source_posts, candidate_posts, context):
    matched = []
    missing = []
    for sequence in sorted(source_posts):
        source = source_posts[sequence]
        candidate = candidate_posts.get(sequence)
        if candidate is None:
            missing.append(sequence)
            continue
        delta = distance(source["pos_server"], candidate["pos_server"])
        matched.append({"update_seq": sequence, "qpc_ns": candidate.get("qpc_ns"),
                        "dist": delta, "source": source["pos_server"],
                        "candidate": candidate["pos_server"]})
    extra = [sequence for sequence in candidate_posts if sequence not in source_posts]
    report = {
        "pairing": "same_original_update_seq",
        "samples": len(matched),
        "missing_frames": len(missing),
        "extra_frames": len(extra),
        "max_dist": max((entry["dist"] for entry in matched), default=None),
        "mean_dist": (sum(entry["dist"] for entry in matched) / len(matched))
        if matched else None,
        "first_divergence": None,
        "tolerance": None,
    }
    for entry in matched:
        if entry["dist"] > 0.0:
            report["first_divergence"] = entry
            break
    return report


def source_owner_posts(server_records, owner_index, context):
    grouped = {}
    for record in server_records:
        if record.get("event") != "post_sim" or record.get("player_index") != owner_index:
            continue
        sequence = need_int(record, "update_seq", context)
        need_vec(record, "pos_server", 3, context)
        if sequence in grouped:
            fail("%s: source capture has duplicate owner post_sim for update_seq %d"
                 % (context, sequence))
        grouped[sequence] = record
    return grouped


def capture_hashes(capture):
    out = {}
    for key in ("client", "server"):
        for path in capture["paths"][key]:
            out[os.path.basename(path)] = sha256_file(path)
    for key in ("controller", "inputs", "meta"):
        path = capture["paths"][key]
        if path:
            out[os.path.basename(path)] = sha256_file(path)
    return out


def summarize_inputs(inputs):
    counts = {kind: 0 for kind in INPUT_KINDS}
    targets = 0
    for item in inputs:
        counts[item["kind"]] = counts.get(item["kind"], 0) + 1
        targets += len(item["targets"])
    return {"by_kind": counts, "total": len(inputs), "targets": targets}


def event_inventory(server_records):
    counts = {}
    for record in server_records:
        name = record.get("event") or "unknown"
        counts[name] = counts.get(name, 0) + 1
    return {name: counts[name] for name in sorted(counts)}


def replay_manifest(capture_dir, output_dir, replayer):
    context = "replay"
    capture = load_capture(capture_dir)
    gamedata = load_gamedata()
    run_id = (capture["meta"] or {}).get("run_id")
    if not run_id:
        for record in capture["server"]:
            if record.get("run_id"):
                run_id = record["run_id"]
                break
    if not run_id:
        fail("capture has no run_id in run_meta.json or trace records")
    validate_capture_identity(capture, run_id, context)
    timing_mode = detect_timing_mode(capture["server"])
    identity = classify_identity(capture["server"], run_id, context)
    instance = classify_instance(capture["server"], identity["game_id"], context)
    if timing_mode == "legacy-derived":
        scene = infer_scene(capture["client"], gamedata, context)
    else:
        scene = exact_scene(capture["server"], identity, gamedata, context)
    posts = posts_by_frame(capture["server"], context)
    physics = physics_by_frame(capture["server"], posts, context)
    sequences = sorted(posts)
    if sequences != list(range(sequences[0], sequences[0] + len(sequences))):
        fail("%s: captured update_seq values are not contiguous" % context)
    if timing_mode == "legacy-derived" and sequences[0] != 1:
        fail("%s: legacy capture frames start at update_seq %d instead of 1"
             % (context, sequences[0]))
    owner_frames = owner_posts(capture["server"], identity["owner_index"], context)
    if [record["update_seq"] for record in owner_frames] != sequences:
        fail("%s: owner post_sim frames do not cover every captured update_seq" % context)
    players = derive_players(identity["joins"], capture["server"], physics,
                             identity["owner_index"], context)
    output_abs = prepare_output(capture_dir, output_dir)
    hashes_before = capture_hashes(capture)
    manifest = {
        "run_id": run_id,
        "game_id": identity["game_id"],
        "map_index": instance["map_index"],
        "owner_index": identity["owner_index"],
        "timing_mode": timing_mode,
        "scene": scene,
        "players": players,
    }
    source_posts = source_owner_posts(capture["server"], identity["owner_index"], context)
    write_context = {
        "run_id": run_id,
        "map_index": instance["map_index"],
        "scene": scene,
    }
    calibration = None
    owner_player = [player for player in players
                    if player["index"] == identity["owner_index"]][0]
    if timing_mode == "legacy-derived":
        calibration = timeline_begin(capture["server"], identity["owner_index"],
                                     owner_player["main_uid"], context)
        timing = frame_timing(posts, sequences, calibration, identity["owner_index"], context)
        writer = build_legacy_records(capture["server"], identity, players, calibration,
                                      posts, physics, sequences, timing, write_context)
        inputs, rejected = build_legacy_inputs(capture["server"], identity, calibration,
                                               players, context)
        for item in inputs:
            writer.add_input(item["seq"], item)
        writer.entries.sort(key=lambda entry: entry[:2])
        unsupported = [
            {"kind": "Rotation",
             "reason": "legacy server trace emits no rotation-request records"},
            {"kind": "Action",
             "reason": "legacy server trace emits no action-request records; action state "
                       "is only present inside captured Movement inputs"},
        ]
    else:
        exact_frames, bot_inputs, dynamic_inputs = exact_frame_records(capture["server"],
                                                                      context)
        for sequence in sequences:
            if sequence not in exact_frames:
                fail("%s: exact capture has no replay_frame for update_seq %d"
                     % (context, sequence))
        writer = build_exact_records(capture["server"], identity, players, posts, physics,
                                     sequences, exact_frames, bot_inputs, dynamic_inputs,
                                     write_context)
        exact_inputs = build_exact_inputs(capture["server"], identity, context)
        queued_records = [record for record in capture["server"]
                          if record.get("event") == "input_queued"]
        if len(queued_records) != len(exact_inputs):
            fail("%s: input_queued record accounting mismatch" % context)
        for item, record in zip(exact_inputs, queued_records):
            item["seq"] = int(record["seq"])
            writer.add_input(item["seq"], item)
        writer.entries.sort(key=lambda entry: entry[:2])
        inputs = exact_inputs
        rejected = {}
        unsupported = []
    manifest["inputs"] = summarize_inputs(inputs)
    ensure_dir(output_abs)
    manifest_path = os.path.join(output_abs, "manifest.xml")
    candidate_path = os.path.join(output_abs, "server_candidate.ndjson")
    with open(manifest_path, "wb") as handle:
        handle.write(writer.render())
    run_info = run_replayer(replayer, manifest_path, candidate_path, context)
    records = parse_candidate(candidate_path, context)
    frame_list = [{"update_seq": sequence, "qpc_ns": int(timing_qpc(posts, sequence,
                                                                   identity["owner_index"],
                                                                   context))}
                  for sequence in sequences]
    candidate_posts = validate_candidate(records, manifest, identity, frame_list, context)
    reproduction = reproduction_error(source_posts, candidate_posts, context)
    copy_capture(capture, output_abs)
    report = build_report(output_abs, tolerance=RAW_TOLERANCE)
    write_json(os.path.join(output_abs, "report.json"), report)
    hashes_after = capture_hashes(capture)
    unchanged = hashes_before == hashes_after
    trajectory = report.get("trajectory") or {}
    identity_report = report.get("identity") or {}
    counts = report.get("counts") or {}
    original_verdict = None
    original_report_path = os.path.join(capture["dir"], "report.json")
    if os.path.exists(original_report_path):
        source_report = read_json(original_report_path, {}) or {}
        verdict = source_report.get("verdict")
        if isinstance(verdict, dict):
            original_verdict = {
                "complete": verdict.get("complete"),
                "physics": verdict.get("physics"),
                "required": verdict.get("required"),
                "first_divergence": verdict.get("first_divergence"),
            }
    inventory = event_inventory(capture["server"])
    meta = {
        "run_id": run_id,
        "capture_dir": capture["dir"],
        "output_dir": output_abs,
        "replayer": os.path.abspath(replayer),
        "replayer_invocation": run_info,
        "replay_valid": True,
        "input_accepted": (manifest["inputs"] or {}).get("total"),
        "timing_mode": timing_mode,
        "bit_exact": timing_mode == "exact",
        "environment_mode": "legacy_previous_frame_snapshots"
        if timing_mode == "legacy-derived" else "exact_bot_inputs",
        "capture_sha256": hashes_before,
        "capture_sha256_after": hashes_after,
        "capture_unchanged": unchanged,
        "manifest_sha256": sha256_file(manifest_path),
        "candidate_sha256": sha256_file(candidate_path),
        "frame_count": len(sequences),
        "frame_first_update_seq": sequences[0],
        "frame_last_update_seq": sequences[-1],
        "owner_index": identity["owner_index"],
        "owner_uids": sorted({player["main_uid"] for player in players
                              if player["index"] == identity["owner_index"]}
                             | {player["sub_uid"] for player in players
                                if player["index"] == identity["owner_index"]}),
        "player_count": len(players),
        "players": [{"index": player["index"], "main_uid": player["main_uid"],
                     "sub_uid": player["sub_uid"],
                     "spawn": player["pos"], "yaw": player["yaw"],
                     "spawn_source": player["spawn_source"]} for player in players],
        "scene": {"wall_area_ids": scene["walls"],
                  "gate_local_ids": [gate["local_id"] for gate in scene["gates"]],
                  "gate_actions": [gate["action"] for gate in scene["gates"]],
                  "wall_source": scene["wall_source"],
                  "gate_source": scene["gate_source"]},
        "source_server_random": {
            "wall_configuration": "recovered from recorded scene data",
            "chosen_wall_area_ids": scene["walls"],
            "variant_index": "not recorded by legacy server trace"
            if timing_mode == "legacy-derived" else "exact replay_scene records walls only",
            "rng_state": {
                "root": int(writer.root.get("rng_state")),
                "source": "legacy source RNG state is not recorded; the replay uses the "
                          "fixed deterministic root seed 2654435769"
                if timing_mode == "legacy-derived" else
                "exact capture restores the recorded per-frame RNG state",
                "frame_rng_state": "not recorded" if timing_mode == "legacy-derived"
                else "recorded on every replay_frame",
                "bit_exact": timing_mode != "legacy-derived",
            },
        },
        "input_counts": manifest["inputs"],
        "input_source": "legacy request events"
        if timing_mode == "legacy-derived" else "exact input_queued records",
        "source_event_inventory": inventory,
        "superseded_legacy_request_records": {
            name: inventory.get(name, 0)
            for name in LEGACY_INPUT_EVENTS + ("input_timeline_begin",)
        } if timing_mode == "exact" else {},
        "unsupported_input_kinds": unsupported,
        "source_rejections": rejected,
        "dynamic_actions": {
            "record_count": inventory.get("replay_dynamic", 0),
            "source": "exact replay_dynamic records applied before World.Update"
            if timing_mode == "exact" else
            "legacy trace records no runtime dynamic action transitions; the replay uses "
            "the recorded initial scene snapshot state",
        },
        "calibration": {
            "source": "input_timeline_begin",
            "qpc_ns": None if timing_mode != "legacy-derived" else calibration["qpc_ns"],
            "server_t": None if timing_mode != "legacy-derived" else calibration["server_t"],
        },
        "precision": {
            "mode": timing_mode,
            "client_t": "source f32 printed with six decimals; not bit-exact",
            "server_t_calibration": "single qpc-to-server_t anchor from input_timeline_begin; "
                                    "100 ns qpc resolution and microsecond-scale logged "
                                    "precision",
            "received_t": "legacy received time calibrated from trace qpc_ns against "
                          "input_timeline_begin; sub-millisecond error is unavoidable",
            "server_t": "legacy frames derive server_t from input_timeline_begin "
                        "server_t/qpc and the frame's earliest physics_move qpc",
            "local_time_ns": "legacy frames reconstruct sim_t base plus exact n/60 "
                             "offsets; sim_t source precision is four decimals",
            "environment": "non-owner poses are recorded after the previous update and "
                           "restored before the next update",
            "tolerance": RAW_TOLERANCE,
        },
        "source_server_reproduction_error": reproduction,
        "raw_client_metrics": {
            "tolerance": RAW_TOLERANCE,
            "samples": trajectory.get("samples"),
            "max_dist": trajectory.get("max_dist"),
            "mean_dist": trajectory.get("mean_dist"),
            "first_divergence": trajectory.get("first_divergence"),
            "independent": trajectory.get("independent"),
            "paired": counts.get("paired"),
            "compare_identity_resolved": identity_report.get("resolved"),
            "compare_identity_reasons": identity_report.get("reasons"),
            "compare_identity_reason_counts": identity_report.get("reason_counts"),
            "physics": (report.get("verdict") or {}).get("physics"),
        },
        "candidate_counts": {
            "post_sim_owner": len(candidate_posts),
            "player_join": len([record for record in records
                                if record.get("event") == "player_join"]),
            "instance_init": len([record for record in records
                                  if record.get("event") == "instance_init"]),
        },
        "original_control_verdict": original_verdict,
    }
    write_json(os.path.join(output_abs, "replay_meta.json"), meta)
    if not unchanged:
        fail("capture files changed during replay")
    if identity_report.get("owner") is None:
        fail("candidate trace has no resolvable owner join")
    if identity_report.get("player_index") != identity["owner_index"]:
        fail("candidate owner player_index does not match the manifest owner")
    if not counts.get("paired"):
        fail("candidate produced no paired client samples")
    return meta


def main(argv=None):
    parser = argparse.ArgumentParser(prog="python -m velqor.replay")
    parser.add_argument("capture_dir")
    parser.add_argument("--output", required=True)
    parser.add_argument("--replayer", default=os.path.join(BUILD, "physics_replay.exe"))
    args = parser.parse_args(argv)
    try:
        meta = replay_manifest(args.capture_dir, args.output, args.replayer)
    except ReplayError as exc:
        sys.stderr.write("VELQOR_ERROR: %s\n" % exc)
        return 2
    except (OSError, ValueError, KeyError, TypeError) as exc:
        sys.stderr.write("VELQOR_ERROR: unexpected replay failure: %s\n" % exc)
        return 2
    trajectory = meta.get("raw_client_metrics") or {}
    reproduction = meta.get("source_server_reproduction_error") or {}
    print("replay run_id=%s timing=%s frames=%d inputs=%d" % (
        meta["run_id"], meta["timing_mode"], meta["frame_count"],
        (meta["input_counts"] or {}).get("total")))
    print("raw25 samples=%s max_dist=%s mean_dist=%s tolerance=%s" % (
        trajectory.get("samples"), trajectory.get("max_dist"),
        trajectory.get("mean_dist"), trajectory.get("tolerance")))
    print("source_reproduction samples=%s max_dist=%s mean_dist=%s" % (
        reproduction.get("samples"), reproduction.get("max_dist"),
        reproduction.get("mean_dist")))
    print("capture_unchanged=%s" % meta.get("capture_unchanged"))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
