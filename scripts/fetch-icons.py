#!/usr/bin/env python3
"""Fetch the interface icons from iconmcp.com (MIT) into native/icons.inc.

Add a name to NAMES and run this again to use another icon; it fetches the missing ones. Delete the
file first to fetch them all. Only names are sent.
"""
import json
import pathlib
import re
import time
import urllib.error
import urllib.request

NAMES = """
align-left archive bar-chart bell bike bluetooth book box briefcase bug building bus calendar camera car cart check
clipboard clock close cloud cloud-fog cloud-lightning cloud-rain cloud-snow coffee contrast copy cpu credit-card
database dollar download droplet external-link file-text film flag folder gamepad gift git-branch git-pull-request
globe graduation-cap hash headphones heart history home image info key link list lock log-out mail message-circle
monitor moon music newspaper paste phone pin plane plus power refresh rocket search server shield sliders sparkles
star sun tag terminal thermometer train trash trophy tv upload user users utensils video volume volume-off warning-
triangle wind wrench
""".split()

STROKE = 1.5


def ask(request):
    """One polite request: wait as long as the server says when it is busy."""
    for _ in range(8):
        try:
            with urllib.request.urlopen(request, timeout=20) as r:
                return json.loads(r.read())["result"]
        except urllib.error.HTTPError as e:
            if e.code != 429:
                raise
            time.sleep(min(int(e.headers.get("retry-after") or 10), 60))
    raise SystemExit("iconmcp.com is busy; try again later")


def get(name):
    call = {"name": "get_icon", "arguments": {"name": name, "size": 16, "stroke": STROKE, "color": "#000"}}
    body = json.dumps({"jsonrpc": "2.0", "id": 1, "method": "tools/call", "params": call}).encode()
    headers = {"content-type": "application/json", "accept": "application/json, text/event-stream", "user-agent": "icon-fetch/1"}
    result = ask(urllib.request.Request("https://iconmcp.com/mcp", body, headers))
    svg = re.search(r"<svg.*?</svg>", result["content"][0]["text"], re.S)
    if result.get("isError") or not svg:
        raise SystemExit(f"{name}: {result['content'][0]['text'][:200]}")
    # Only plain shapes belong here.
    tags = set(re.findall(r"<\s*([a-zA-Z]+)", svg[0]))
    if tags - {"svg", "g", "path", "line", "polyline", "polygon", "circle", "ellipse", "rect"} or "href" in svg[0]:
        raise SystemExit(f"{name}: unexpected content {tags}")
    return re.sub(r"\s+", " ", svg[0].replace('\\"', '"'))


path = pathlib.Path(__file__).resolve().parent.parent / "native" / "icons.inc"
have = dict(re.findall(r'^\{"([^"]+)", (.*)\},$', path.read_text(), re.M)) if path.exists() else {}
lines = ["// Icons from https://iconmcp.com, Copyright (c) 2026 UI8, MIT License (see THIRD_PARTY.md).",
         "// Written by scripts/fetch-icons.py; do not edit."]
for name in NAMES:
    if name not in have:
        have[name] = json.dumps(get(name))
        print("fetched", name, flush=True)
        time.sleep(0.7)
    lines.append('{"%s", %s},' % (name, have[name]))
path.write_text("\n".join(lines) + "\n")
print(f"{len(NAMES)} icons in {path.name}")
