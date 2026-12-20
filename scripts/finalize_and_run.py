#!/usr/bin/env python3
import argparse
import json
import shutil
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path


def iso_now_utc() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def resolve_project_dir(path_str: str) -> Path:
    path = Path(path_str).expanduser()
    if path.is_file():
        if path.name != "project.cir.json":
            raise ValueError("Expected a .cir folder or project.cir.json file.")
        return path.parent
    return path


def load_project_json(project_dir: Path) -> dict:
    project_json = project_dir / "project.cir.json"
    if not project_json.exists():
        raise FileNotFoundError(f"Missing project.cir.json in {project_dir}")
    with project_json.open("r", encoding="utf-8") as f:
        data = json.load(f)
    if not isinstance(data, dict):
        raise ValueError("project.cir.json is not an object.")
    return data


def collect_asset_paths(data: dict) -> list:
    paths = []

    def add_path(value):
        if isinstance(value, str) and value.strip():
            paths.append(value.strip())

    for ch in data.get("channels", []):
        if not isinstance(ch, dict):
            continue
        mesh = ch.get("mesh", {})
        blend = ch.get("blend", {})
        black = ch.get("black_level", {})
        photo = ch.get("photometric", {})
        color = ch.get("color_correction", {})
        sl = ch.get("structured_light", {})

        add_path(mesh.get("path", ""))
        add_path(blend.get("path", ""))
        adaptive = blend.get("content_adaptive", {})
        if isinstance(adaptive, dict):
            add_path(adaptive.get("map_path", ""))

        add_path(black.get("mask_path", ""))
        add_path(black.get("map_path", ""))
        add_path(photo.get("gain_path", ""))
        add_path(color.get("lut_path", ""))
        add_path(color.get("lut3d_path", ""))
        add_path(sl.get("baseline_path", ""))

    return paths


def copy_assets(project_dir: Path, bundle_dir: Path, rel_paths: list) -> tuple:
    copied = []
    missing = []

    for rel in rel_paths:
        rel_path = Path(rel)
        if rel_path.is_absolute():
            src = rel_path
            dst = rel_path
        else:
            src = project_dir / rel_path
            dst = bundle_dir / rel_path

        if not src.exists():
            missing.append(str(src))
            continue

        try:
            if src.resolve() == dst.resolve():
                continue
        except FileNotFoundError:
            pass

        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, dst)
        copied.append(str(dst))

    return copied, missing


def find_runtime_exe(repo_root: Path, prefer_vk: bool) -> str:
    name = "vk_runtime_player" if prefer_vk else "runtime_player"
    candidates = [
        repo_root / "build-release" / "apps" / name / name,
        repo_root / "build" / "apps" / name / name,
        repo_root / "build" / "apps" / name,
    ]
    for candidate in candidates:
        if candidate.is_file():
            return str(candidate)

    from shutil import which

    in_path = which(name)
    if in_path:
        return in_path
    return ""


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Export a runtime bundle and launch runtime_player."
    )
    parser.add_argument(
        "project",
        nargs="?",
        default=".",
        help="Path to .cir project folder (or project.cir.json).",
    )
    parser.add_argument(
        "--bundle",
        default="",
        help="Bundle output folder (default: <project>/bundle).",
    )
    parser.add_argument(
        "--runtime",
        default="",
        help="Path to runtime_player executable (overrides auto-detect).",
    )
    parser.add_argument(
        "--vk",
        action="store_true",
        help="Use vk_runtime_player instead of runtime_player.",
    )
    parser.add_argument(
        "--no-watch",
        action="store_true",
        help="Disable watch mode in the runtime.",
    )
    args = parser.parse_args()

    try:
        project_dir = resolve_project_dir(args.project)
    except Exception as e:
        print(f"Error: {e}", file=sys.stderr)
        return 2

    try:
        data = load_project_json(project_dir)
    except Exception as e:
        print(f"Error: {e}", file=sys.stderr)
        return 2

    if args.bundle:
        bundle_dir = Path(args.bundle).expanduser()
        if not bundle_dir.is_absolute():
            bundle_dir = project_dir / bundle_dir
    else:
        bundle_dir = project_dir / "bundle"
    bundle_dir.mkdir(parents=True, exist_ok=True)

    data["modified_utc"] = iso_now_utc()
    bundle_json = bundle_dir / "project.cir.json"
    with bundle_json.open("w", encoding="utf-8") as f:
        json.dump(data, f, indent=2)
        f.write("\n")

    rel_paths = collect_asset_paths(data)
    copied, missing = copy_assets(project_dir, bundle_dir, rel_paths)

    print(f"Bundle exported to: {bundle_dir}")
    if missing:
        print("Warning: missing files (first 10):")
        for p in missing[:10]:
            print(f"  - {p}")
        if len(missing) > 10:
            print(f"  ... and {len(missing) - 10} more")

    runtime_exe = args.runtime
    if not runtime_exe:
        repo_root = Path(__file__).resolve().parents[1]
        runtime_exe = find_runtime_exe(repo_root, args.vk)
    if not runtime_exe:
        print("Error: runtime_player executable not found. Use --runtime.", file=sys.stderr)
        return 3

    cmd = [runtime_exe, "--project", str(bundle_dir)]
    if not args.no_watch and not args.vk:
        cmd.append("--watch")
    print("Launching:", " ".join(cmd))
    return subprocess.call(cmd)


if __name__ == "__main__":
    raise SystemExit(main())
