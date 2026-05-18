#!/usr/bin/env python3
"""Fetch model repositories into gitignored PathoCore cache directories."""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]

MODELS = {
    "virchow": {
        "repo": "paige-ai/Virchow",
        "dir": ROOT / "models" / "virchow" / "weights",
        "gated": True,
        "track": "product",
    },
    "uni": {
        "repo": "MahmoodLab/UNI",
        "dir": ROOT / "models" / "uni" / "weights",
        "gated": True,
        "track": "research",
    },
    "phikon-v2": {
        "repo": "owkin/phikon-v2",
        "dir": ROOT / "models" / "phikon-v2" / "weights",
        "gated": False,
        "track": "research",
    },
    "virchow2": {
        "repo": "paige-ai/Virchow2",
        "dir": ROOT / "models" / "virchow2" / "weights",
        "gated": False,
        "track": "research",
    },
    "gigapath": {
        "repo": "prov-gigapath/prov-gigapath",
        "dir": ROOT / "models" / "gigapath" / "weights",
        "gated": True,
        "track": "research",
    },
}


def redacted(cmd: list[str]) -> list[str]:
    out: list[str] = []
    skip_next = False
    for value in cmd:
        if skip_next:
            out.append("<redacted>")
            skip_next = False
            continue
        out.append(value)
        if value == "--token":
            skip_next = True
    return out


def run(cmd: list[str], env: dict[str, str]) -> int:
    print("+", " ".join(redacted(cmd)))
    return subprocess.call(cmd, cwd=ROOT, env=env)


def ensure_huggingface_hub() -> bool:
    try:
        import huggingface_hub  # noqa: F401

        return True
    except Exception:
        print("huggingface_hub is missing; installing into current Python environment.")
        code = subprocess.call([sys.executable, "-m", "pip", "install", "huggingface_hub"])
        return code == 0


def fetch_model(model_id: str, env: dict[str, str]) -> dict[str, object]:
    spec = MODELS[model_id]
    target = spec["dir"]
    target.mkdir(parents=True, exist_ok=True)
    token = env.get("HF_TOKEN") or env.get("HUGGINGFACE_HUB_TOKEN")
    if spec["gated"] and not token:
        return {
            "model": model_id,
            "repo": spec["repo"],
            "status": "skipped",
            "reason": "gated model requires HF_TOKEN",
        }

    if shutil.which("huggingface-cli"):
        cmd = [
            "huggingface-cli",
            "download",
            str(spec["repo"]),
            "--local-dir",
            str(target),
            "--local-dir-use-symlinks",
            "False",
        ]
        if token:
            cmd.extend(["--token", token])
        code = run(cmd, env)
    else:
        if not ensure_huggingface_hub():
            return {"model": model_id, "repo": spec["repo"], "status": "failed", "reason": "pip install failed"}
        script = (
            "from huggingface_hub import snapshot_download; "
            "import os; "
            f"snapshot_download(repo_id='{spec['repo']}', local_dir=r'{target}', "
            "local_dir_use_symlinks=False, token=os.environ.get('HF_TOKEN') or os.environ.get('HUGGINGFACE_HUB_TOKEN'))"
        )
        code = run([sys.executable, "-c", script], env)

    if code == 0:
        status = "ok"
        reason = ""
    elif spec["gated"]:
        status = "needs-access"
        reason = "gated repository rejected the current token or terms are not accepted"
    else:
        status = "failed"
        reason = "download command failed"

    result = {
        "model": model_id,
        "repo": spec["repo"],
        "target": str(target),
        "status": status,
        "track": spec["track"],
    }
    if reason:
        result["reason"] = reason
    return result


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--model", default="virchow", help="model id or all")
    args = parser.parse_args()

    if args.model == "all":
        selected = list(MODELS)
    elif args.model in MODELS:
        selected = [args.model]
    else:
        raise SystemExit(f"unknown model: {args.model}")

    env = os.environ.copy()
    results = [fetch_model(model, env) for model in selected]
    print(json.dumps(results, indent=2))
    return 0 if all(result["status"] in {"ok", "skipped", "needs-access"} for result in results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
