#!/usr/bin/env python3
"""
CLI helper for testing and controlling Vibepollo-Stereo3D's unified live 3D hub.

Examples:
  # Inspect/update via Vibepollo Web UI HTTPS API (uses BASIC auth prompt or --user/--pass):
  ./stereo3d_bridge_cli.py get --user admin --password ...
  ./stereo3d_bridge_cli.py set --user admin --password ... --separation 0.045 --output rgbd

  # Connect directly to Vibepollo's localhost hook bridge (127.0.0.1:47995) as a mock ReShade hook:
  ./stereo3d_bridge_cli.py watch --name reshade-superdepth3d --app mock.exe --shader SuperDepth3D.fx
"""

import argparse
import base64
import json
import socket
import ssl
import sys
import urllib.request


def api_request(host, port, path, method="GET", body=None, user=None, password=None):
    url = f"https://{host}:{port}{path}"
    data = json.dumps(body).encode("utf-8") if body is not None else None
    req = urllib.request.Request(url, data=data, method=method)
    if data is not None:
        req.add_header("Content-Type", "application/json")
    if user is not None and password is not None:
        tok = base64.b64encode(f"{user}:{password}".encode("utf-8")).decode("ascii")
        req.add_header("Authorization", f"Basic {tok}")
    ctx = ssl._create_unverified_context()
    with urllib.request.urlopen(req, context=ctx, timeout=5) as resp:
        return json.loads(resp.read().decode("utf-8"))


def cmd_get(args):
    res = api_request(args.host, args.api_port, "/api/stereo3d/state", "GET", None, args.user, args.password)
    print(json.dumps(res, indent=2))


def cmd_set(args):
    patch = {}
    if args.enabled is not None:
        patch["enabled"] = args.enabled.lower() in ("1", "true", "yes", "on")
    if args.output is not None:
        patch["output"] = args.output
    if args.mode is not None:
        patch["mode"] = args.mode
    if args.separation is not None:
        patch["separation"] = args.separation
    if args.convergence is not None:
        patch["convergence"] = args.convergence
    if args.hud_flatten is not None:
        patch["hud_flatten"] = args.hud_flatten.lower() in ("1", "true", "yes", "on")
    if args.hud_strength is not None:
        patch["hud_strength"] = args.hud_strength
    if args.depth_invert is not None:
        patch["depth_invert"] = args.depth_invert.lower() in ("1", "true", "yes", "on")
    if args.depth_debug is not None:
        patch["depth_debug"] = args.depth_debug.lower() in ("1", "true", "yes", "on")
    if args.eye_swap is not None:
        patch["eye_swap"] = args.eye_swap.lower() in ("1", "true", "yes", "on")
    res = api_request(args.host, args.api_port, "/api/stereo3d/state", "POST", patch, args.user, args.password)
    print(json.dumps(res, indent=2))


def cmd_watch(args):
    hello = {
        "type": "hello",
        "name": args.name,
        "app": args.app,
        "shader": args.shader,
        "pid": args.pid,
    }
    with socket.create_connection((args.bridge_host, args.bridge_port), timeout=5) as sock:
        sock.settimeout(None)
        sock.sendall((json.dumps(hello) + "\n").encode("utf-8"))
        f = sock.makefile("r", encoding="utf-8")
        for line in f:
            line = line.strip()
            if not line:
                continue
            print(line, flush=True)


def main():
    p = argparse.ArgumentParser(description="Vibepollo Stereo3D Bridge CLI")
    sub = p.add_subparsers(dest="cmd", required=True)

    for name in ("get", "set"):
        sp = sub.add_parser(name)
        sp.add_argument("--host", default="127.0.0.1")
        sp.add_argument("--api-port", type=int, default=47990)
        sp.add_argument("--user")
        sp.add_argument("--password")
        if name == "set":
            sp.add_argument("--enabled")
            sp.add_argument("--output", choices=["off", "sbs", "rgbd", "tab"])
            sp.add_argument("--mode", help="0..5 or off/rgbd_half/sbs_full/native_half")
            sp.add_argument("--separation", type=float)
            sp.add_argument("--convergence", type=float)
            sp.add_argument("--hud-flatten")
            sp.add_argument("--hud-strength", type=float)
            sp.add_argument("--depth-invert")
            sp.add_argument("--depth-debug")
            sp.add_argument("--eye-swap")

    wp = sub.add_parser("watch", help="Connect to localhost NDJSON bridge as a mock shader hook")
    wp.add_argument("--bridge-host", default="127.0.0.1")
    wp.add_argument("--bridge-port", type=int, default=47995)
    wp.add_argument("--name", default="reshade-superdepth3d")
    wp.add_argument("--app", default="mock-game.exe")
    wp.add_argument("--shader", default="SuperDepth3D.fx")
    wp.add_argument("--pid", type=int, default=12345)

    args = p.parse_args()
    if args.cmd == "get":
        cmd_get(args)
    elif args.cmd == "set":
        cmd_set(args)
    else:
        cmd_watch(args)


if __name__ == "__main__":
    sys.exit(main() or 0)
