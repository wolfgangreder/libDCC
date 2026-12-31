"""One protocol per test case: Markdown to read, JSON to process, raw data."""
import hashlib
import json


def _row(*cells):
    return "| " + " | ".join(str(c).replace("|", "\\|") for c in cells) + " |"


def _sent(signal):
    """Equal packets in a row are combined."""
    out = []
    for p in signal.packets:
        if out and out[-1][0] == p.group:
            out[-1][1] += 1
        else:
            out.append([p.group, 1, p.data.hex(" ").upper(), p.label])
    return [{"count": n, "bytes": data, "meaning": label} for _, n, data, label in out]


def write(folder, case, result, reason, steps, info):
    """steps: list of (checks.Step, setup checks, decoder checks)."""
    data = {"case": case["id"], "title": case["title"], "result": result, "reason": reason,
            "timing": case["timing"], **info, "steps": []}
    md = [f"# {case['id']}: {result}", "", case["title"], ""]
    if reason:
        md += [f"**Reason:** {reason}", ""]
    md += ["| Test | |", "|---|---|"]
    md += [_row(name.replace("_", " "), value) for name, value in info.items()]
    t = case["timing"]
    md += [_row("timing", f"half-bits {t['one']} µs (1), {t['zero']} µs (0), {t['preamble']} sync bits"), ""]
    for n, (step, setup, decoder) in enumerate(steps, 1):
        raw = f"{case['id']}-{n}.npz"
        step.capture.save(folder / raw)
        digest = hashlib.sha256((folder / raw).read_bytes()).hexdigest()
        checks = [{"part": part, "name": c.name, "ok": bool(c.ok), "expected": c.expected,
                   "measured": c.measured} for part, l in (("setup", setup), ("decoder", decoder)) for c in l]
        data["steps"].append({"title": step.title, "sent": _sent(step.signal), "checks": checks,
                              "raw_file": raw, "raw_sha256": digest})
        md += [f"## Step {n}: {step.title}" if len(steps) > 1 else "## Measurement", "",
               "| Sent | Bytes | Meaning |", "|---|---|---|"]
        md += [_row(f"{s['count']} ×", f"`{s['bytes']}`", s["meaning"]) for s in _sent(step.signal)]
        md += ["", "| Check | Expected | Measured | |", "|---|---|---|---|"]
        md += [_row(c["name"], c["expected"], c["measured"], "ok" if c["ok"] else "**NOT OK**")
               for c in checks]
        md += ["", f"Raw data: `{raw}`, SHA-256 `{digest}`", ""]
    (folder / f"{case['id']}.md").write_text("\n".join(md))
    (folder / f"{case['id']}.json").write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n")


def summary(folder, results, info):
    """results: list of (case, result, reason)."""
    md = ["# Test run", "", "| Test | |", "|---|---|"]
    md += [_row(name.replace("_", " "), value) for name, value in info.items()]
    md += ["", "| Test case | Result | |", "|---|---|---|"]
    md += [_row(f"[{c['id']}]({c['id']}.md)", r, reason or c["title"]) for c, r, reason in results]
    (folder / "README.md").write_text("\n".join(md) + "\n")
    (folder / "summary.json").write_text(json.dumps(
        {**info, "results": {c["id"]: r for c, r, _ in results}}, indent=2, ensure_ascii=False) + "\n")
