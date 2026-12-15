#!/usr/bin/env python3
# Copyright (c) 2026 Bus Pirate (http://buspirate.com)
# SPDX-License-Identifier: MIT
"""
Post the size report of a pull request as a comment on it.

The CMake workflow saves the size report of each platform as the artifact
size-report-<platform>. The workflow size_comment.yaml runs after it, with a
token that can write even when the pull request comes from a fork, and runs:

    python3 -I tools/size_comment.py

The script lists the artifacts of the run, downloads only the ones named
size-report-<platform>, and reads the file size_report.md of each zip in
memory: it writes nothing to disk and runs no code from the pull request. It
finds the open pull request whose head is the commit the run was made for,
then creates or updates one comment on it.

The reports come from the pull request's own build, which can write anything
into them. Every line must have the shape of a line that the workflow or
tools/size_report.py writes, and the comment is built from the fields of those
lines with each name and path in a code span and each byte count with
thousands separators, so a report cannot put a mention, an issue or commit
reference, an outside link or HTML into the comment. A report with any other
line is left out, with a note. The numbers are still those of the pull
request's build: the comment says so, and names .github/workflows/build.yaml
or tools/size_report.py when the pull request changes them. Only a run of
.github/workflows/build.yaml itself is read.

A pull request gets a comment when a size changed, when a report could not be
read or shows no table, or when the label "size report" asked for it. Once it
has one, each later run of its current head updates it, unless the comment
already holds a newer run. A run that made no report leaves a comment about
the same head as it is, and a failed download stops the script before it
changes anything. The label runs the CMake workflow again, and the script
removes it when it handles a run of the pull request's current head, except
for a run with no report when SIZE_REPORT_ONLY_WITH_LABEL is true.

SIZE_REPORT_ONLY_WITH_LABEL in .github/workflows/build.yaml picks when the
CMake workflow makes a report. false: on every push to a pull request. true:
only while the pull request has the label. A CMake run takes it from the
commit it builds, the pull request merged into main; the script takes it from
main. With true, the label stays until a run of the pull request's head makes
a report, the script posts a report only while the label is there or when the
comment holds an earlier attempt of the same run, and it does nothing for a
run that made none.

GITHUB_REPOSITORY, GITHUB_SERVER_URL, RUN_ID, CONCLUSION, HEAD_SHA,
HEAD_OWNER, HEAD_BRANCH and WORKFLOW_PATH describe the run. gh makes the API
calls, with GH_TOKEN. --dry-run prints what the script would do and changes
nothing.
"""

import argparse
import io
import json
import os
import re
import subprocess
import sys
import urllib.parse
import zipfile

LABEL = "size report"
BOT = "github-actions[bot]"
# A comment edited on the web page comes back with CRLF line ends.
MARKER = re.compile(r"<!-- size-report run=([0-9]{1,20}) head=([0-9a-f]{40}) -->\r?\n")
FILES = (".github/workflows/build.yaml", "tools/size_report.py")
SETTING = "SIZE_REPORT_ONLY_WITH_LABEL"
BUILD_YAML = os.path.join(os.path.dirname(os.path.abspath(__file__)), os.pardir, *FILES[0].split("/"))
# The API lists at most this many files of a pull request.
MAX_FILES = 3000

# An honest report has under 100 lines and zips to under 2 KB.
MAX_ZIP = 64 * 1024
MAX_BYTES = 48 * 1024
MAX_LINES = 200
MAX_ROWS = 100
MAX_PLATFORMS = 8
# The API refuses a longer comment: "Body is too long (maximum is 65536 characters)".
MAX_COMMENT = 60000

ARTIFACT = re.compile(r"size-report-([a-z0-9_]{1,32})")

# The characters of each field, as tools/size_report.py writes it.
NAME = r"[A-Za-z0-9_.-]{1,64}"
REGION = r"[A-Za-z0-9_]{1,32}"
BYTES = r"(?:-|[0-9]{1,12})"
CHANGE = r"(?:-|0|[+-][0-9]{1,12})"
SHA = r"[0-9a-f]{7,40}"
SYMBOL = r"`[A-Za-z0-9_.]{1,256}`"
PATH = r"[A-Za-z0-9_./+@~-]{1,200}"
USE = r"[0-9]{1,6}\.[0-9]{2}% of [0-9]{1,12} (?:B|KiB|MiB|GiB)"

REGION_HEAD = "| Target | Region | Base (bytes) | PR (bytes) | Change | PR use |"
REGION_RULE = "|---|---|--:|--:|--:|--:|"
SYMBOL_HEADING = "#### RAM symbols that changed size"
SYMBOL_HEAD = "| Symbol | Region | Defined in | Base (bytes) | PR (bytes) | Change | Targets |"
SYMBOL_RULE = "|---|---|---|--:|--:|--:|---|"
BASE_FAILED = 'The base did not build: see the log of the step "Build the base for the size report".'
SCRIPT_FAILED = 'tools/size_report.py failed: see the log of the step "Size report".'

# Every line a report can hold after its title, and what it is.
LINES = [(kind, re.compile(pattern)) for kind, pattern in (
    ("blank", r""),
    ("base", rf"Base: main at `(?P<base>{SHA})`\. PR: this PR merged into main, `(?P<merge>{SHA})`\. "
             r"This job built both with the same compiler and Pico SDK\."),
    ("note", re.escape(BASE_FAILED)),
    ("note", re.escape(SCRIPT_FAILED)),
    ("no_elf", rf"No \.elf file in (?P<path>{PATH}): nothing to compare\."),
    ("only_in", rf"Only in the (?P<side>PR|base), not compared: (?P<names>{NAME}(?:, {NAME}){{0,31}})\."),
    ("fixed", re.escape(REGION_HEAD)),
    ("fixed", re.escape(REGION_RULE)),
    ("region", rf"\| (?P<target>{NAME}) \| (?P<region>{REGION}) \| (?P<base>{BYTES}) \| (?P<pr>{BYTES}) \| "
               rf"(?P<change>{CHANGE}) \| (?P<use>{USE})? \|"),
    ("unchanged", rf"(?P<regions>{REGION}(?:, {REGION}){{0,15}}) did not change\."),
    ("symbols", re.escape(SYMBOL_HEADING)),
    ("none", r"None\."),
    ("fixed", re.escape(SYMBOL_HEAD)),
    ("fixed", re.escape(SYMBOL_RULE)),
    ("symbol", rf"\| (?P<names>{SYMBOL}(?:, {SYMBOL}){{0,63}}) \| (?P<region>{REGION}) \| "
               rf"(?P<where>-|{PATH}(?::[0-9]{{1,7}})?) \| (?P<base>[0-9]{{1,12}}) \| (?P<pr>[0-9]{{1,12}}) \| "
               rf"(?P<change>{CHANGE}) \| (?P<targets>all|{NAME}(?:, {NAME}){{0,15}}) \|"),
    ("hidden", r"The (?P<count>[0-9]{1,6}) rows with the smallest changes are not shown\."),
    ("hidden", r"The row with the smallest change is not shown\."),
)]


class Refused(Exception):
    """A report that the comment leaves out; the message says why."""


def parse_report(text, platform):
    """The fields of one size_report.md; Refused if a line has no expected shape."""
    lines = text.split("\n")
    if lines[-1] == "":
        lines.pop()
    if not lines or lines[0] != f"### Size report for {platform}":
        raise Refused(f"its first line is not the title of `{platform}`")
    if len(lines) > MAX_LINES:
        raise Refused(f"it has more than {MAX_LINES} lines")
    report = {"base": None, "notes": [], "only_in": [], "regions": [], "unchanged": None,
              "symbols": None, "hidden": None}
    for number, line in enumerate(lines[1:], 2):
        for kind, pattern in LINES:
            match = pattern.fullmatch(line)
            if match:
                break
        else:
            raise Refused(f"line {number} is not one that the workflow writes")
        fields = match.groupdict()
        once = {"base": "base", "unchanged": "unchanged", "symbols": "symbols", "hidden": "hidden"}
        if kind in once and report[once[kind]] is not None:
            raise Refused(f"line {number} repeats a line that comes once")
        if kind == "base":
            report["base"] = (fields["base"], fields["merge"])
        elif kind == "note":
            report["notes"].append(line)
        elif kind == "no_elf":
            report["notes"].append(f"No .elf file in `{fields['path']}`: nothing to compare.")
        elif kind == "only_in":
            report["only_in"].append((fields["side"], fields["names"].split(", ")))
        elif kind == "region":
            report["regions"].append(fields)
        elif kind == "unchanged":
            report["unchanged"] = fields["regions"].split(", ")
        elif kind == "symbols":
            report["symbols"] = []
        elif kind == "symbol":
            if report["symbols"] is None:
                raise Refused(f"line {number} is a symbol row before its heading")
            fields["names"] = [n.strip("`") for n in fields["names"].split(", ")]
            report["symbols"].append(fields)
        elif kind == "hidden":
            report["hidden"] = line
        if len(report["regions"]) + len(report["symbols"] or []) > MAX_ROWS:
            raise Refused(f"it has more than {MAX_ROWS} rows")
    return report


def has_change(report):
    """True when a region, a symbol or the set of targets changed."""
    return (any(row["change"] != "0" for row in report["regions"]) or bool(report["symbols"])
            or bool(report["only_in"]))


def code(names):
    return ", ".join(f"`{name}`" for name in names)


def num(text):
    """A byte count with thousands separators: GitHub links a bare run of 7 digits
    that starts the hash of a commit of the repository."""
    sign, digits = (text[0], text[1:]) if text[:1] in "+-" else ("", text)
    return f"{sign}{int(digits):,}" if digits.isdigit() else text


def use(text):
    """The PR use column, its size in bytes with thousands separators."""
    return re.sub(r"(?<=of )[0-9]+", lambda m: f"{int(m.group()):,}", text or "")


def render(platform, report):
    """The lines of one report for the comment, every name and path in a code span."""
    out = [f"### Size report for `{platform}`", ""]
    if report["base"]:
        base, merge = report["base"]
        out += [f"Base: main at `{base}`. PR: this PR merged into main, `{merge}`. "
                "This job built both with the same compiler and Pico SDK.", ""]
    for note in report["notes"]:
        out += [note, ""]
    for side, names in report["only_in"]:
        out += [f"Only in the {side}, not compared: {code(names)}.", ""]
    if report["regions"]:
        out += [REGION_HEAD, REGION_RULE]
        out += [f"| `{r['target']}` | `{r['region']}` | {num(r['base'])} | {num(r['pr'])} | "
                f"{num(r['change'])} | {use(r['use'])} |" for r in report["regions"]] + [""]
    if report["unchanged"]:
        out += [f"{code(report['unchanged'])} did not change.", ""]
    if report["symbols"] is not None:
        out += [SYMBOL_HEADING, ""]
        if not report["symbols"]:
            out += ["None.", ""]
        else:
            out += [SYMBOL_HEAD, SYMBOL_RULE]
            for s in report["symbols"]:
                where = s["where"] if s["where"] == "-" else f"`{s['where']}`"
                targets = s["targets"] if s["targets"] == "all" else code(s["targets"].split(", "))
                out.append(f"| {code(s['names'])} | `{s['region']}` | {where} | {num(s['base'])} | "
                           f"{num(s['pr'])} | {num(s['change'])} | {targets} |")
            out += [""] + ([report["hidden"], ""] if report["hidden"] else [])
    return out[:-1]


def comment_body(env, run_url, reports, changed_files, all_files=True):
    """The comment for a run: its reports, or a note when the run made none."""
    head = env["HEAD_SHA"][:7]
    intro = [f"<!-- size-report run={env['RUN_ID']} head={env['HEAD_SHA']} -->"]
    if not reports:
        intro.append(f"No size report for `{head}`: [this CMake run]({run_url}) ended with "
                     f"`{env['CONCLUSION']}` and saved none.")
    else:
        intro.append(f"Size report for `{head}` from [this CMake run]({run_url}), which built the "
                     "pull request's own code. A newer report replaces it here.")
        if env["CONCLUSION"] != "success":
            intro.append(f"The run ended with `{env['CONCLUSION']}`.")
        if changed_files:
            intro.append(f"This pull request changes {code(changed_files)}, the code that made "
                         "these numbers.")
        elif not all_files:
            intro.append(f"This pull request changes {MAX_FILES} files or more, so this comment "
                         f"cannot tell whether it changes {code(FILES)}.")
    intro.append(f"A maintainer can make a new report with the label `{LABEL}`.")
    sections = []
    for platform in sorted(reports):
        report, reason = reports[platform]
        sections += [""] + (render(platform, report) if report else [
            f"### Size report for `{platform}`", "",
            f"Not shown here, because {reason}. The summary page of the run has it."])
    body = "\n".join(intro + sections) + "\n"
    if len(body) > MAX_COMMENT:
        body = "\n".join(intro + ["", "The reports are too long for a comment. "
                                      "The summary page of the run has them."]) + "\n"
    return body


def gh(args, data=None):
    """Run gh api with ARGS, DATA as its JSON input; returns stdout."""
    cmd = ["gh", "api"] + args
    if data is not None:
        cmd += ["--input", "-"]
    return subprocess.run(cmd, check=True, stdout=subprocess.PIPE, text=True, encoding="utf-8",
                          input=None if data is None else json.dumps(data)).stdout


def gh_bytes(args, limit):
    """The bytes gh api prints for ARGS; Refused past LIMIT bytes.

    A failed download raises CalledProcessError: the report may be fine, so
    the script stops and leaves the comment as it is.
    """
    proc = subprocess.Popen(["gh", "api"] + args, stdout=subprocess.PIPE)
    data = proc.stdout.read(limit + 1)
    if len(data) > limit:
        proc.kill()
        proc.wait()
        raise Refused(f"its artifact is longer than {limit} bytes")
    if proc.wait():
        raise subprocess.CalledProcessError(proc.returncode, ["gh", "api"] + args)
    return data


def gh_lines(args):
    """One JSON value a line, as gh api --paginate --jq '... | @json' prints them."""
    # split("\n"), as str.splitlines() also splits at U+2028 inside a JSON string.
    return [json.loads(line) for line in gh(args).split("\n") if line]


def read_zip(data):
    """The text of size_report.md in an artifact zip, read in memory.

    Refused when the zip has no size_report.md, or it is too long, packed in
    another way than the upload client packs it, or not ASCII.
    """
    try:
        archive = zipfile.ZipFile(io.BytesIO(data))
        info = archive.getinfo("size_report.md")
        # zipfile caps what it reads only for stored and deflated members, so no
        # other method is read.
        if info.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
            raise Refused("its size_report.md is neither stored nor deflated")
        if info.file_size > MAX_BYTES:
            raise Refused(f"its size_report.md is longer than {MAX_BYTES} bytes")
        with archive.open(info) as f:
            text = f.read(MAX_BYTES + 1)
    except Refused:
        raise
    except Exception:
        raise Refused("it is not a zip with a size_report.md") from None
    if len(text) > MAX_BYTES:
        raise Refused(f"its size_report.md is longer than {MAX_BYTES} bytes")
    try:
        return text.decode("ascii")
    except UnicodeDecodeError:
        raise Refused("it holds a character that is not ASCII") from None


def read_reports(repo, run_id):
    """{platform: (report, None)} for each report that passes, (None, reason) for the others.

    One page of the run's artifacts is read: a run of the workflow makes a few.
    """
    listing = json.loads(gh([f"repos/{repo}/actions/runs/{run_id}/artifacts?per_page=100"]))
    newest = {}
    for artifact in listing["artifacts"]:
        match = ARTIFACT.fullmatch(artifact["name"])
        # A job run again keeps the artifacts of both attempts, and the ids of
        # artifacts are not in time order: the one created last counts.
        key = (artifact.get("created_at") or "", artifact["id"])
        if match and key > newest.get(match.group(1), ((), None))[0]:
            newest[match.group(1)] = (key, artifact)
    newest = {platform: artifact for platform, (_, artifact) in newest.items()}
    reports = {}
    for platform in sorted(newest)[:MAX_PLATFORMS]:
        artifact = newest[platform]
        try:
            if artifact["expired"]:
                raise Refused("its artifact has expired")
            if artifact["size_in_bytes"] > MAX_ZIP:
                raise Refused(f"its artifact is larger than {MAX_ZIP} bytes")
            text = read_zip(gh_bytes([f"repos/{repo}/actions/artifacts/{artifact['id']}/zip"], MAX_ZIP))
            reports[platform] = (parse_report(text, platform), None)
        except Refused as e:
            reports[platform] = (None, str(e))
    return reports


def run_env():
    """The run's values from the environment, each checked."""
    patterns = {
        "GITHUB_REPOSITORY": r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+",
        "GITHUB_SERVER_URL": r"https://[A-Za-z0-9.-]+",
        "RUN_ID": r"[0-9]{1,20}",
        "CONCLUSION": r"[a-z_]{1,32}",
        "HEAD_SHA": r"[0-9a-f]{40}",
        # Empty when the event has no head repository.
        "HEAD_OWNER": r"[A-Za-z0-9-]*",
        "HEAD_BRANCH": r".*",
        "WORKFLOW_PATH": r".+",
    }
    env = {}
    for key, pattern in patterns.items():
        env[key] = os.environ.get(key, "")
        if not re.fullmatch(pattern, env[key]):
            sys.exit(f"size_comment: {key} is missing or not valid")
    return env


def only_with_label(path=None):
    """The setting SIZE_REPORT_ONLY_WITH_LABEL of build.yaml: true, or false when it is not there.

    The CMake workflow compares it with 'true' and ignores case. The script
    takes true or false, in any case and quoted or not, as a plain key at the
    start of a line. It stops on any other value, such as an expression it
    cannot work out, on the name in any other form outside a comment line (a
    flow mapping, a quoted key), and when the file sets it twice: the workflow
    would take the one nearest to its steps.
    """
    try:
        with open(path or BUILD_YAML, encoding="utf-8") as f:
            text = f.read()
    except OSError as e:
        sys.exit(f"size_comment: cannot read {FILES[0]}: {e.strerror}")
    text = "\n".join(line for line in text.splitlines() if not line.lstrip().startswith("#"))
    values = re.findall(rf"^[ \t]*{SETTING}[ \t]*:[ \t]*(\S*)", text, re.M)
    if text.count(SETTING) != len(values) + text.count("env." + SETTING):
        sys.exit(f"size_comment: {FILES[0]} names {SETTING} in a form the script does not read")
    if len(values) > 1:
        sys.exit(f"size_comment: {FILES[0]} sets {SETTING} {len(values)} times")
    if not values:
        return False
    match = re.fullmatch(r"""(["']?)(true|false)\1""", values[0], re.I)
    if not match:
        sys.exit(f"size_comment: {FILES[0]} sets {SETTING} to {values[0]!r}: write true or false")
    return match.group(2).lower() == "true"


def find_pull(repo, owner, branch, sha):
    """The open pull request into main whose head is SHA, or None.

    The workflow_run event names no pull request when it comes from a fork,
    so the search goes by the head's owner and branch.
    """
    pulls = json.loads(gh(["-X", "GET", f"repos/{repo}/pulls", "-f", "state=open",
                           "-f", f"head={owner}:{branch}", "-f", "base=main",
                           "-f", "per_page=100"]))
    for pull in pulls:
        if pull["head"]["sha"] == sha:
            return pull
    return None


def find_comment(repo, number):
    """(id, body, run id, head) of the comment this script made on the pull request, or None."""
    for comment in gh_lines(["--paginate", f"repos/{repo}/issues/{number}/comments?per_page=100",
                             "--jq", f'.[] | select(.user.login == "{BOT}") | {{id, body}} | @json']):
        match = MARKER.match(comment["body"])
        if match:
            return comment["id"], comment["body"], int(match.group(1)), match.group(2)
    return None


def measuring_files(repo, number):
    """(the files of FILES that the pull request changes, renames or deletes, whether the list was whole)."""
    entries = gh_lines(["--paginate", f"repos/{repo}/pulls/{number}/files?per_page=100",
                        "--jq", '.[] | [.filename, .previous_filename // ""] | @json'])
    touched = {name for names in entries for name in names}
    return [name for name in FILES if name in touched], len(entries) < MAX_FILES


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0].strip())
    parser.add_argument("--dry-run", action="store_true", help="print what it would do, change nothing")
    args = parser.parse_args()

    env = run_env()
    repo = env["GITHUB_REPOSITORY"]
    label_only = only_with_label()
    print(f"{SETTING}: {str(label_only).lower()}")
    # skipped: another label; action_required: a run that waits for approval,
    # whose approved attempt completes again.
    if env["CONCLUSION"] in ("skipped", "action_required"):
        print(f"The run ended with {env['CONCLUSION']}: nothing to post.")
        return
    # The job's if: compares paths without case, so a Build.yaml would pass it.
    if env["WORKFLOW_PATH"] != FILES[0]:
        print(f"The run is not one of {FILES[0]}: nothing to post.")
        return
    if not env["HEAD_OWNER"] or not env["HEAD_BRANCH"]:
        print("The run has no head repository or branch: nothing to post.")
        return
    reports = read_reports(repo, env["RUN_ID"])
    # The label, if any, stays for the next run that makes a report.
    if label_only and not reports:
        print(f"The run made no size report, and {SETTING} is true: nothing to post.")
        return
    pull = find_pull(repo, env["HEAD_OWNER"], env["HEAD_BRANCH"], env["HEAD_SHA"])
    if pull is None:
        print(f"No open pull request into main has {env['HEAD_SHA'][:7]} as its head "
              f"(closed, or a newer push): nothing to post.")
        return
    number = pull["number"]
    labels = [label["name"] for label in pull["labels"] if label["name"].casefold() == LABEL]

    def act(what, api_args, data=None):
        if not args.dry_run:
            gh(api_args, data)
        print(f"#{number}: {what}" + (" (dry run)" if args.dry_run else ""))

    def remove_labels():
        for name in labels:
            try:
                act(f"label \"{name}\" removed", ["-X", "DELETE",
                    f"repos/{repo}/issues/{number}/labels/{urllib.parse.quote(name, safe='')}"])
            except subprocess.CalledProcessError:
                # The API answers 404 when someone removed the label first.
                print(f"#{number}: the label \"{name}\" could not be removed")

    comment = find_comment(repo, number)
    if comment and comment[2] > int(env["RUN_ID"]):
        print(f"#{number}: comment {comment[0]} holds the newer run {comment[2]}: nothing to post.")
        return
    if not reports and comment and comment[3] == env["HEAD_SHA"]:
        print(f"#{number}: the run made no report; comment {comment[0]} keeps the report of this head.")
        remove_labels()
        return
    # A pull request can set the setting false in its own build.yaml: it still
    # gets a comment only through the label, or as a new attempt of a run that
    # posted one, which only someone with write access can start.
    if label_only and not labels and not (comment and comment[2] == int(env["RUN_ID"])):
        print(f"#{number}: no label \"{LABEL}\" on it, and {SETTING} is true: nothing to post.")
        return
    parsed = [report for report, _ in reports.values() if report]
    changed = any(has_change(report) for report in parsed)
    unknown = any(not report["regions"] for report in parsed)
    failed = len(parsed) < len(reports)
    if comment is None and not (changed or unknown or failed or labels):
        print(f"#{number}: {'no size change' if reports else 'no report'} and no comment yet: "
              "nothing to post.")
        return
    run_url = f"{env['GITHUB_SERVER_URL']}/{repo}/actions/runs/{env['RUN_ID']}"
    files, all_files = measuring_files(repo, number) if reports else ([], True)
    body = comment_body(env, run_url, reports, files, all_files)
    if comment is None:
        act("comment created", ["-X", "POST", f"repos/{repo}/issues/{number}/comments"], {"body": body})
    elif comment[1] != body:
        act(f"comment {comment[0]} updated",
            ["-X", "PATCH", f"repos/{repo}/issues/comments/{comment[0]}"], {"body": body})
    else:
        print(f"#{number}: comment {comment[0]} is up to date.")
    remove_labels()
    if args.dry_run:
        print(body, end="")


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as e:
        sys.exit(f"size_comment: {' '.join(e.cmd[:4])} failed with exit code {e.returncode}")
