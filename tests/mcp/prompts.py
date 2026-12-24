"""Acceptance run of Platemaker's MCP tools with a model: each prompt of a list through Claude Code (`claude -p`, Haiku
by default) with Platemaker's tools only, on a fresh copy of the demo, opened and rendered first. A person reads what
it did against each prompt's expectation: a model answers differently each time, so nothing here passes or fails.

Usage: python -I tests/mcp/prompts.py --exe <build>/Platemaker.exe [--work DIR] [--model haiku] [--deferred] [--only NAME]
                                       [--claude PATH] tests/mcp/prompts/<list>.md ...
A list holds prompts separated by a line `---`. A line `Expect: …` is not sent: it says what to look for. A line
`Picture: name` is not sent either: the last picture the prompt made is saved as pictures/name.png too. A block that
starts with `Always:` is no prompt: its text goes before each one of the list. In a list with a line `Fresh` there,
each prompt starts on the demo as first opened and rendered, and one that made no picture is asked once more. In a
prompt, {demo} is the copy's folder and {fonts} the repository's fonts folder. The prompts of any other list share
one instance, so each sees what the ones before it left.
--deferred: the tools are found by a tool search instead of all being loaded, as a client with many servers does.
Claude Code then at times answers a prompt in one turn with no tool called, writing its calls as text (seen with
Haiku; the cause is not established): run that prompt again.
Output, per list, in <work>/<list>/: NN.jsonl (the transcript), NN.md (the prompt, its expectation, every call and
answer, the final text) and NN-K.png (every picture a tool answered with).
"""
import base64
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))   # python -I leaves the script's folder out
import mcptest  # noqa: E402

PROJECT = "Chapter 01"
PROMPT_TIMEOUT_S = 900


def extra(parser):
    parser.add_argument("lists", nargs="+", type=Path, help="prompt lists (.md)")
    parser.add_argument("--model", default="haiku")
    parser.add_argument("--deferred", action="store_true", help="tools found by a tool search, not all loaded")
    parser.add_argument("--only", default="", help="only the prompts whose Picture: name holds this")
    parser.add_argument("--claude", default=shutil.which("claude.exe") or shutil.which("claude"),
                        help="the Claude Code executable (default: from PATH)")


def prompts_of(path):
    """(prompt, expectation, picture's name) for each prompt of the list at @p path; whether each starts afresh."""
    result, always, fresh = [], "", False
    for block in path.read_text(encoding="utf-8").split("\n---\n"):
        if block.strip().startswith("Always:"):
            lines = block.strip()[len("Always:"):].strip().splitlines()
            fresh = "Fresh" in lines
            always = "\n".join(l for l in lines if l != "Fresh") + "\n\n"
            continue
        lines = block.strip().splitlines()
        said = {key: " ".join(l[len(key):].strip() for l in lines if l.startswith(key)) for key in ("Expect:", "Picture:")}
        prompt = "\n".join(l for l in lines if not l.startswith(tuple(said))).strip()
        if prompt:
            result.append((always + prompt, said["Expect:"], said["Picture:"]))
    return result, fresh


def summary(events, png_prefix):
    """The transcript as markdown, and the pictures written beside it."""
    md, pictures = [], 0
    for e in events:
        msg = e.get("message", {})
        for c in msg.get("content", []) if isinstance(msg.get("content"), list) else []:
            if c.get("type") == "tool_use":
                md.append(f"**call** `{c['name']}` `{json.dumps(c.get('input', {}), ensure_ascii=False)}`")
            elif c.get("type") == "tool_result":
                parts = c.get("content") if isinstance(c.get("content"), list) else [{"type": "text",
                                                                                         "text": c.get("content")}]
                for p in parts:
                    if p.get("type") == "image":
                        pictures += 1
                        png = png_prefix.with_name(f"{png_prefix.name}-{pictures}.png")
                        png.write_bytes(base64.b64decode(p["source"]["data"]))
                        md.append(f"> picture: {png.name}")
                    elif p.get("text"):
                        md.append("> " + str(p.get("text")).replace("\n", "\n> "))
        if e.get("type") == "result":
            md.append("\n**final** " + str(e.get("result", "")))
            md.append(f"\n_{e.get('num_turns')} turns, {e.get('duration_ms')} ms, cost {e.get('total_cost_usd')}_")
    return "\n\n".join(md)


def run_list(args, path):
    out = args.work / path.stem
    if out.exists() and not args.only:
        shutil.rmtree(out)
    out.mkdir(parents=True, exist_ok=True)
    # An empty folder outside any repository: Claude Code would tell the model of the one around it.
    cwd = Path(tempfile.mkdtemp(prefix="platemaker-mcp-"))
    prompts, fresh = prompts_of(path)
    asked = [one for one in enumerate(prompts, 1) if args.only in one[1][2]]
    for batch in ([[one] for one in asked] if fresh else [asked]):
        workspace = mcptest.fresh_workspace(args.work)
        with mcptest.Instance(args.exe):
            setup = mcptest.Bridge(args.exe)
            setup.call("workspace_open", {"path": workspace.as_posix(), "discard": True})
            mcptest.rendered(setup, PROJECT)   # a balloon needs its page on the strip
            setup.close()
            for n, (prompt, expect, picture) in batch:
                made = ask(args, path.stem, out, cwd, workspace, n, prompt, expect, picture)
                if fresh and picture and not made:
                    ask(args, path.stem, out, cwd, workspace, n, prompt, expect, picture)


def ask(args, name, out, cwd, workspace, n, prompt, expect, picture):
    """Runs prompt @p n of list @p name and writes what it did to @p out; whether it made the picture asked for."""
    text = prompt.replace("{demo}", workspace.parent.as_posix()).replace("{fonts}", (mcptest.REPO / "fonts").as_posix())
    config = args.work / "mcp.json"
    config.write_text(json.dumps({"mcpServers": {"platemaker": {
        "command": str(args.exe), "args": ["mcp"], "env": {"PLATEMAKER_MCP_SOCKET": mcptest.SOCKET}}}}, indent=2),
        encoding="utf-8")
    shots = Path(os.environ["PLATEMAKER_MCP_STAGE"]) / "pictures"   # what the screenshot tool drew, at its full size
    if shots.exists():
        shutil.rmtree(shots)
    run = subprocess.run(
        [args.claude, "-p", "--model", args.model, "--mcp-config", str(config), "--strict-mcp-config",
         "--allowedTools", "mcp__platemaker", "--setting-sources", "project",
         # no built-in tool: Platemaker's are all it has (and the tool search, when deferred)
         "--tools", "ToolSearch" if args.deferred else "",
         "--output-format", "stream-json", "--verbose", text],
        capture_output=True, text=True, encoding="utf-8", cwd=cwd, timeout=PROMPT_TIMEOUT_S,
        env=dict(os.environ, ENABLE_TOOL_SEARCH="true" if args.deferred else "false"))
    for left in out.glob(f"{n:02}-*.png"):   # an earlier try's
        left.unlink()
    (out / f"{n:02}.jsonl").write_text(run.stdout, encoding="utf-8")
    events = [json.loads(l) for l in run.stdout.splitlines() if l.strip().startswith("{")]
    md = f"# Prompt {n}\n\n{text}\n\n**Expect:** {expect or '(not given)'}\n\n" + summary(events, out / f"{n:02}")
    if run.returncode:
        md += f"\n\n**exit {run.returncode}**\n\n```\n{run.stderr[-3000:]}\n```"
    (out / f"{n:02}.md").write_text(md, encoding="utf-8")
    made = sorted(shots.glob("*.png"))
    if picture and made:
        (out / "pictures").mkdir(exist_ok=True)
        shutil.copy(made[-1], out / "pictures" / f"{picture}.png")
    missing = " NO PICTURE" if picture and not made else ""
    print(f"{name} {n:02} {picture}: exit {run.returncode}{missing}, {out / f'{n:02}.md'}")
    return bool(made)


def main():
    args = mcptest.arguments(__doc__.splitlines()[0], extra)
    if not args.claude:
        raise SystemExit("no Claude Code: give --claude or put claude on PATH")
    for path in args.lists:
        run_list(args, path)


if __name__ == "__main__":
    main()
