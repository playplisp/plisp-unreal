#!/usr/bin/env python3
"""Write THIRD-PARTY-NOTICES.md for the p'lisp library bundled in the plugin.

Lists every Rust crate linked into plisp-capi (normal dependencies, for the given target) with its version,
licence and the licence text shipped in the crate, as MIT and BSD licences require.

    tools/third-party-notices.py <plisp checkout> <target triple>... > THIRD-PARTY-NOTICES.md
"""
import json
import pathlib
import subprocess
import sys

ALLOWED = {"MIT", "Apache-2.0", "BSD-3-Clause", "MIT OR Apache-2.0", "Apache-2.0 OR MIT"}


def main() -> None:
    src, targets = sys.argv[1], sys.argv[2:]
    pkgs, seen = {}, set()
    for target in targets:  # the union over every platform the plugin ships
        meta = json.loads(subprocess.check_output(
            ["cargo", "metadata", "--format-version", "1", "--filter-platform", target], cwd=src))
        pkgs.update({p["id"]: p for p in meta["packages"]})
        nodes = {n["id"]: n for n in meta["resolve"]["nodes"]}
        root = next(p["id"] for p in meta["packages"] if p["name"] == "plisp-capi")
        stack = [root]
        done = set()
        while stack:
            i = stack.pop()
            if i in done:
                continue
            done.add(i)
            for d in nodes[i]["deps"]:
                if any(k["kind"] is None for k in d["dep_kinds"]):
                    stack.append(d["pkg"])
        seen |= done

    out = ["# Third-party notices", "",
           "The p'lisp library in this plugin (`plisp_capi`) is built from https://github.com/playplisp/plisp "
           "(MIT OR Apache-2.0) and links the Rust crates below. Each crate's licence text follows its entry.", ""]
    bad = []
    for p in sorted((pkgs[i] for i in seen), key=lambda p: p["name"]):
        lic = p.get("license") or "see licence file"
        if lic not in ALLOWED:
            bad.append(f'{p["name"]}: {lic}')
        out += [f'## {p["name"]} {p["version"]}', "", f"Licence: {lic}", ""]
        crate_dir = pathlib.Path(p["manifest_path"]).parent
        files = sorted(f for f in crate_dir.iterdir()
                       if f.is_file() and f.name.upper().startswith(("LICENSE", "LICENCE", "COPYING")))
        if not files:  # a workspace member: its licence files sit at the workspace root
            root_dir = pathlib.Path(meta["workspace_root"])
            files = sorted(f for f in root_dir.iterdir() if f.is_file() and f.name.upper().startswith("LICENSE"))
        for f in files:
            out += [f"<details><summary>{f.name}</summary>", "", "```", f.read_text(errors="replace").strip(), "```",
                    "", "</details>", ""]
    if bad:
        sys.exit("licences not on the allowed list: " + ", ".join(bad))
    print("\n".join(out))


if __name__ == "__main__":
    main()
