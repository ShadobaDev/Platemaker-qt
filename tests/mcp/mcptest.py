"""What check.py and prompts.py share: a fresh copy of the demo workspace, a Platemaker started on it on a socket of
its own (PLATEMAKER_MCP_SOCKET), so it runs beside the author's, as a stage (PLATEMAKER_MCP_STAGE): with settings of
its own, and every place in it to press; and a bridge to it (`Platemaker.exe mcp`).

The executable is a build of the GUI with its Qt DLLs beside it (windeployqt, as for any MCP client). It is stopped
at the end by its own process.
"""
import argparse
import json
import os
import shutil
import subprocess
import time
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
DEMO = HERE / "demo"
SOCKET = "platemaker-mcp-test"   # arguments() adds the run's own mark, so runs with a --work each go side by side
READY_TIMEOUT_S = 60
RENDER_TIMEOUT_S = 300
POLL_S = 1


def arguments(description, extra=None):
    """--exe (or PLATEMAKER_EXE) and --work (by default mcp-test beside the executable), and what @p extra adds."""
    parser = argparse.ArgumentParser(description=description)
    parser.add_argument("--exe", default=os.environ.get("PLATEMAKER_EXE"),
                        help="the Platemaker.exe to test (default: PLATEMAKER_EXE)")
    parser.add_argument("--work", help="where the copy and the results go (default: mcp-test beside the executable)")
    if extra:
        extra(parser)
    args = parser.parse_args()
    if not args.exe or not Path(args.exe).is_file():
        parser.error("no Platemaker.exe: give --exe or set PLATEMAKER_EXE")
    args.exe = Path(args.exe).resolve()
    args.work = Path(args.work).resolve() if args.work else args.exe.parent / "mcp-test"
    global SOCKET
    SOCKET += f"-{zlib.crc32(str(args.work).encode('utf-8')):08x}"
    return args


def environment():
    return dict(os.environ, PLATEMAKER_MCP_SOCKET=SOCKET)


def fresh_workspace(work):
    """The demo copied into @p work/demo, its workspace file's paths pointed at the copy; the file's path."""
    copy = work / "demo"
    stage = work / "settings"   # as first installed, at every run
    for left in (copy, stage):
        if left.exists():
            shutil.rmtree(left)
    stage.mkdir(parents=True)
    os.environ["PLATEMAKER_MCP_STAGE"] = str(stage)
    shutil.copytree(DEMO, copy)
    template = copy / "demo.platemaker.json.in"
    workspace = copy / "demo.platemaker.json"
    workspace.write_bytes(template.read_bytes().replace(b"{demo}", copy.as_posix().encode("utf-8")))
    template.unlink()
    # A page that is not one yet, for adding one.
    shutil.copy(copy / "pages" / "003.png", copy / "spare.png")
    return workspace


class Bridge:
    """One connection to the running Platemaker; closing it ends a session it holds, as a dropped client does."""

    def __init__(self, exe):
        self.proc = subprocess.Popen([str(exe), "mcp"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
                                     encoding="utf-8", env=environment())
        self.id = 0

    def request(self, method, params=None):
        self.id += 1
        self.proc.stdin.write(json.dumps({"jsonrpc": "2.0", "id": self.id, "method": method,
                                          "params": params or {}}) + "\n")
        self.proc.stdin.flush()
        line = self.proc.stdout.readline()
        if not line:
            raise RuntimeError(f"the bridge closed during {method}")
        return json.loads(line)

    def call(self, name, arguments=None):
        """A tool's answer: (its text, or "" for a picture; whether it is an error; the answer whole)."""
        answer = self.request("tools/call", {"name": name, "arguments": arguments or {}})
        result = answer.get("result", {})
        content = result.get("content", [{}])
        return content[0].get("text", ""), bool(result.get("isError")), result

    def close(self):
        self.proc.stdin.close()
        self.proc.wait(timeout=30)


class Instance:
    """A Platemaker on the test socket, for a `with` block: started, waited for, stopped by its own process."""

    def __init__(self, exe):
        self.exe = exe

    def __enter__(self):
        self.app = subprocess.Popen([str(self.exe)], env=environment())
        deadline = time.time() + READY_TIMEOUT_S
        while time.time() < deadline:
            probe = Bridge(self.exe)
            try:
                if "result" in probe.request("ping"):
                    probe.close()
                    return self
            except (RuntimeError, OSError):
                pass
            probe.proc.kill()
            time.sleep(POLL_S)
        self.app.terminate()
        raise SystemExit(f"Platemaker did not answer on {SOCKET}")

    def __exit__(self, *exc):
        self.app.terminate()
        self.app.wait(timeout=30)


def rendered(bridge, project):
    """Renders @p project to its end (anyway: nothing stops to ask) in a session of its own; render_status's last."""
    bridge.call("take_control", {"application": "mcp-test"})
    bridge.call("render", {"project": project, "anyway": True})
    bridge.call("release_control")
    deadline = time.time() + RENDER_TIMEOUT_S
    while time.time() < deadline:
        status = json.loads(bridge.call("render_status")[0])
        if not status.get("rendering"):
            return status
        time.sleep(POLL_S)
    raise SystemExit(f"{project} did not finish rendering")
