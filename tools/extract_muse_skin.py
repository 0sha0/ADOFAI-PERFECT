import argparse
import hashlib
import json
import shutil
import subprocess
import sys
from pathlib import Path

import UnityPy


def export_skin(game, output, dependencies):
    bundles = game / "MuseDash_Data/StreamingAssets/aa/StandaloneWindows64"
    output.mkdir(parents=True, exist_ok=True)
    sources = output / "source"
    sources.mkdir(exist_ok=True)
    selected = {
        "char_9_amiya_battle_assets_all_": {
            "char_9_amiya": "amiya.png",
            "char_9_amiya.skel": "char_9_amiya.skel",
            "char_9_amiya.atlas": "char_9_amiya.atlas",
        },
        "gamescene_01_assets_all_": {
            "s01_atlas": "enemies.png", "s01_atlas.atlas": "s01_atlas.atlas",
            "0111_road.skel": "0111_road.skel", "0111_air.skel": "0111_air.skel",
            "0111_air_double": "double.png", "0111_air_double.skel": "0111_air_double.skel",
            "0111_air_double.atlas": "0111_air_double.atlas",
        },
    }
    provenance = []
    for prefix, wanted in selected.items():
        matches = sorted(bundles.glob(prefix + "*.bundle"))
        if len(matches) != 1:
            raise RuntimeError(f"Expected one {prefix} bundle, found {len(matches)}")
        bundle = matches[0]
        environment = UnityPy.load(str(bundle))
        found = set()
        for obj in environment.objects:
            if obj.type.name not in {"Texture2D", "TextAsset"}:
                continue
            data = obj.read()
            name = getattr(data, "m_Name", "")
            if name not in wanted:
                continue
            target = wanted[name]
            if obj.type.name == "Texture2D":
                data.image.save(output / target)
            else:
                script = data.m_Script
                raw = script if isinstance(script, bytes) else script.encode("utf-8", errors="surrogateescape")
                (sources / target).write_bytes(raw)
            found.add(name)
        if found != set(wanted):
            raise RuntimeError(f"Missing assets in {bundle.name}: {set(wanted) - found}")
        provenance.append({"bundle": bundle.name, "sha256": hashlib.sha256(bundle.read_bytes()).hexdigest()})
    clips = ["in_nor_33", "in_up_23", "in_down_23", "out_p", "out_g", "standby"]
    character = ["run"] + [f"{lane}_hit_perfect_{number}" for lane in ("road", "air") for number in range(1, 5)]
    character += [f"{lane}_hit_great_{number}" for lane in ("road", "air") for number in range(1, 4)]
    character += ["double_hit_1", "double_hit_2", "press", "up_press_hit", "down_press_hit", "road_hit_miss", "hurt"]
    models = [("amiya", "char_9_amiya", character, "char_9_amiya"),
              ("ground", "0111_road", clips, "s01_atlas"),
              ("air", "0111_air", clips, "s01_atlas"),
              ("double", "0111_air_double", clips, "0111_air_double")]
    node = shutil.which("node")
    if not node:
        raise RuntimeError("Node.js is required to bake Spine 3.8 animations")
    baker = Path(__file__).with_name("bake_muse_spine.cjs")
    for name, model, animations, atlas in models:
        subprocess.run([node, str(baker.resolve()), str(dependencies.resolve()), str(sources.resolve()), model,
                        str((output / (name + ".mesh")).resolve()), ",".join(animations), atlas], check=True)
    manifest = {
        "character": "char_9_amiya", "spineVersion": "3.8.99", "meshFormat": "MSH1", "sampleRate": 60,
        "sources": provenance,
        "models": {name: {"source": model, "animations": animations} for name, model, animations, _ in models},
        "files": {path.name: {"bytes": path.stat().st_size, "sha256": hashlib.sha256(path.read_bytes()).hexdigest()}
                  for path in sorted(output.iterdir()) if path.suffix in {".mesh", ".png"}},
    }
    (output / "manifest.json").write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"Exported Amiya, single and double note animations to {output.resolve()}")


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    parser = argparse.ArgumentParser()
    parser.add_argument("game", type=Path)
    parser.add_argument("--inspect", nargs="+", default=["amiya"])
    parser.add_argument("--output", type=Path)
    parser.add_argument("--textures", action="store_true")
    parser.add_argument("--skin", action="store_true")
    parser.add_argument("--dependencies", type=Path, default=Path(".reverse/muse-skin-patterns/spine-bake/node_modules"))
    args = parser.parse_args()
    if args.skin:
        export_skin(args.game, args.output or Path("MuseSkin"), args.dependencies)
        return
    args.output = args.output or Path(".reverse/muse-skin-patterns")
    bundles = args.game / "MuseDash_Data/StreamingAssets/aa/StandaloneWindows64"
    args.output.mkdir(parents=True, exist_ok=True)
    inventory = []
    for path in bundles.glob("*.bundle"):
        if not any(token.lower() in path.name.lower() for token in args.inspect):
            continue
        print(path.name, flush=True)
        environment = UnityPy.load(str(path))
        for obj in environment.objects:
            if obj.type.name not in {"Texture2D", "Sprite", "TextAsset", "MonoBehaviour", "AnimationClip", "GameObject"}:
                continue
            try:
                data = obj.read()
                name = getattr(data, "m_Name", "")
                entry = {"bundle": path.name, "id": obj.path_id, "type": obj.type.name, "name": name}
                if obj.type.name == "Texture2D":
                    entry.update(width=data.m_Width, height=data.m_Height)
                    if args.textures and name:
                        data.image.save(args.output / (name + ".png"))
                if obj.type.name == "TextAsset":
                    text = data.m_Script
                    raw = text if isinstance(text, bytes) else text.encode("utf-8", errors="surrogateescape")
                    entry["preview"] = raw[:240].decode("utf-8", errors="replace")
                    (args.output / (name if name else str(obj.path_id))).write_bytes(raw)
                if obj.type.name == "MonoBehaviour":
                    tree = obj.read_typetree()
                    entry["keys"] = list(tree)
                    (args.output / (path.stem + "-" + str(obj.path_id) + ".json")).write_text(json.dumps(tree, ensure_ascii=False, indent=2), encoding="utf-8")
                inventory.append(entry)
            except Exception as error:
                inventory.append({"bundle": path.name, "id": obj.path_id, "type": obj.type.name, "error": str(error)})
    (args.output / "inventory.json").write_text(json.dumps(inventory, ensure_ascii=False, indent=2), encoding="utf-8")
    for entry in inventory:
        print(json.dumps(entry, ensure_ascii=False)[:550])


if __name__ == "__main__":
    main()
