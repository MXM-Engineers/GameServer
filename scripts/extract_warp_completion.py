import argparse
from pathlib import Path
import xml.etree.ElementTree as ET

from extract_horizontal_motion import REPO, resolve_case


EVENT_TYPES = {"TimeEvent", "HideEvent", "AttackEvent", "ActionEvent", "Polymorph"}
CONTAINERS = {"ActionState", "Parallel", "Group", "LoopPlay"}


def completion_modes(node, animation, deferred=False):
    kind = node.get("Type")
    children = node.findall("StatePlay")
    if kind == "Animation":
        return {deferred} if int(node.attrib["AnimationIndex"]) == animation else set()
    if kind in EVENT_TYPES:
        return set()
    if kind not in CONTAINERS:
        raise ValueError(f"Unsupported WARP completion container: {kind}")
    sequential = kind in {"Group", "LoopPlay"} and not any(child.get("Type") in EVENT_TYPES for child in children)
    modes = set()
    for child in children:
        modes.update(completion_modes(child, animation, deferred or sequential))
    return modes


def extract(data_root, characters, action_base):
    classes = {}
    for master in ET.parse(characters).getroot().findall("INFO"):
        class_name = master.find("StatsComData").attrib["_class"]
        key = master.find("Kfm_ComData").attrib["KeyName"]
        for alias in (class_name.removeprefix("CLASS_TYPE_"), key):
            existing = classes.setdefault(alias.casefold(), (class_name, key))
            if existing != (class_name, key):
                raise ValueError(f"Ambiguous class alias: {alias}")

    rows = ET.parse(action_base).getroot().findall("ActionBase")
    identities = {
        (row.attrib["Class"].casefold(), row.attrib["BehaviorState"])
        for row in rows
        if row.get("CommandType") == "MOVE" and row.get("Param1") == "MOVE_PRESET_WARP"
    }
    output = ET.Element("WarpCompletion")
    for short_class, state in sorted(identities):
        class_name, key = classes[short_class]
        group = [row for row in rows if row.attrib["Class"].casefold() == short_class and row.attrib["BehaviorState"] == state]
        if any(row.get("Stance") for row in group):
            raise ValueError(f"Unsupported WARP stance routing: {class_name} {state}")
        last_index = max(int(row.attrib["AnimationIndex"]) for row in group)
        animations = {int(row.attrib["AnimationId"]) for row in group if int(row.attrib["AnimationIndex"]) == last_index}
        if len(animations) != 1:
            raise ValueError(f"Ambiguous WARP final animation: {class_name} {state}")
        animation = animations.pop()
        source = resolve_case(data_root, f"Graphic/Creature/Pc/{key}/{key}.xml")
        states = [node for node in ET.parse(source).getroot().findall(".//StatePlay[@Type='ActionState']") if node.get("State") == state]
        if len(states) != 1:
            raise ValueError(f"Expected one WARP state: {class_name} {state}")
        modes = completion_modes(states[0], animation)
        if len(modes) != 1:
            raise ValueError(f"Ambiguous WARP completion phase: {class_name} {state} {animation}")
        ET.SubElement(output, "Profile", {
            "class": class_name,
            "action": state,
            "source": source.relative_to(data_root).as_posix(),
            "finalAnimation": str(animation),
            "deferredFinalClip": "true" if modes.pop() else "false",
        })
    if not identities:
        raise ValueError("No WARP actions found")
    return ET.ElementTree(output)


def main():
    parser = argparse.ArgumentParser(description="Extract authored WARP final-clip completion phases.")
    parser.add_argument("data_root", type=Path)
    parser.add_argument("--characters", type=Path, default=REPO / "gamedata/CREATURE_CHARACTER.xml")
    parser.add_argument("--action-base", type=Path, default=REPO / "gamedata/ActionBase.xml")
    parser.add_argument("--output", type=Path, default=REPO / "gamedata/WarpCompletion.xml")
    args = parser.parse_args()
    tree = extract(args.data_root.resolve(), args.characters, args.action_base)
    ET.indent(tree, space="  ")
    tree.write(args.output, encoding="utf-8", xml_declaration=True)
    print(f"Wrote {len(tree.getroot())} WARP completion profiles to {args.output}")


if __name__ == "__main__":
    main()
