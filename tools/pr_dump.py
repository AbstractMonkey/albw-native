#!/usr/bin/env python3
"""Dump the PRs merged since a tag (docs/specs/SPEC-release-flow.md 4.4) for release notes.

    python tools/pr_dump.py [--since vX.Y.Z] [--until origin/master] [--repo spacestate1/albw-native] [-o FILE]

PR numbers come from GitHub's commit-to-PR lookup for every commit in <since>..<until> (any merge
method, rebase merges included), plus the subject patterns "(#N)" and "Merge pull request #N"; only
PRs merged into --base (default master) are kept. For each PR: title, merge time, author, body, issue comments, review bodies
and review comments, read with `gh api` (gh must be signed in). Default --since: the newest release tag.
The release-notes agent reads this file and nothing else.
"""
import argparse
import json
import re
import subprocess
import sys


def run(*cmd):
    return subprocess.run(cmd, check=True, capture_output=True, text=True, encoding="utf-8").stdout


def gh(path):
    lists = ("comments", "reviews", "pulls")   # list endpoints: every page
    return json.loads(run("gh", "api", "--paginate", "--slurp", path)) if path.endswith(lists) \
        else json.loads(run("gh", "api", path))


def flat(pages):
    """gh --paginate --slurp returns a list of pages"""
    return [x for page in pages for x in (page if isinstance(page, list) else [page])]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--since", help="tag to start after (default: the newest v* tag)")
    ap.add_argument("--until", default="origin/master")
    ap.add_argument("--repo", default="spacestate1/albw-native")
    ap.add_argument("--base", default="master", help="keep PRs merged into this branch")
    ap.add_argument("-o", "--out", default="-")
    a = ap.parse_args()
    since = a.since or run("git", "describe", "--tags", "--abbrev=0", "--match", "v*", a.until).strip()
    log = run("git", "log", "--format=%H %s", f"{since}..{a.until}").splitlines()
    nums = set()
    for line in log:
        sha, _, s = line.partition(" ")
        for m in re.finditer(r"\(#(\d+)\)\s*$|^Merge pull request #(\d+)", s):
            nums.add(int(m.group(1) or m.group(2)))
        for pr in flat(gh(f"repos/{a.repo}/commits/{sha}/pulls")):
            if pr.get("merged_at") and pr.get("base", {}).get("ref") == a.base:
                nums.add(pr["number"])
    nums = sorted(nums)
    out = []
    for n in nums:
        p = gh(f"repos/{a.repo}/pulls/{n}")
        if not p.get("merged_at") or p["base"]["ref"] != a.base:
            continue
        ic = flat(gh(f"repos/{a.repo}/issues/{n}/comments"))
        rv = flat(gh(f"repos/{a.repo}/pulls/{n}/reviews"))
        rc = flat(gh(f"repos/{a.repo}/pulls/{n}/comments"))
        out.append({
            "number": n, "title": p["title"], "merged_at": p["merged_at"], "author": p["user"]["login"],
            "url": p["html_url"], "body": p["body"] or "",
            "comments": [{"author": c["user"]["login"], "body": c["body"]} for c in ic],
            "reviews": [{"author": r["user"]["login"], "state": r["state"], "body": r["body"]} for r in rv if r.get("body")],
            "review_comments": [{"author": c["user"]["login"], "path": c["path"], "body": c["body"]} for c in rc],
        })
        print(f"#{n} {p['title'][:70]}", file=sys.stderr)
    doc = {"repo": a.repo, "since": since, "until": a.until, "prs": out}
    text = json.dumps(doc, indent=1, ensure_ascii=False)
    if a.out == "-":
        sys.stdout.reconfigure(encoding="utf-8")
        print(text)
    else:
        with open(a.out, "w", encoding="utf-8", newline="\n") as f:
            f.write(text + "\n")
        print(f"{len(out)} PRs since {since} -> {a.out}", file=sys.stderr)


if __name__ == "__main__":
    main()
