# SPDX-License-Identifier: MIT
"""Derive text-input optical size from bounded, process-owned glyph observations."""
import gzip
import hashlib
import json
from pathlib import Path

OPSZ = int.from_bytes(b"opsz", "little")


def derive(trace, probe):
    provenance = probe["provenance"]
    signature = hashlib.sha256((provenance["referenceExecutableSha256"] + provenance["nativeRuntimeSha256"] + probe["caseText"]).encode()).hexdigest().upper()
    if signature != provenance["signature"]:
        raise ValueError("Stale native text-input tree")
    fonts = {part["font"] for part in probe["tree"] if part["type"] == "TextBox" and part.get("font")}
    if len(fonts) != 1:
        raise ValueError("Missing or conflicting text-input font families")
    cases, glyphs, samples = {}, {}, []
    for event in trace["events"]:
        thread = event.get("thread")
        if event["event"] == "case":
            cases[thread] = event["case"]
            glyphs.pop(thread, None)
        elif event["event"] == "glyph-run":
            glyphs[thread] = event
        elif event["event"] == "font-axis" and event["tag"] == OPSZ:
            case, glyph = cases.get(thread, ""), glyphs.get(thread, {})
            if case.startswith("textbox.") and glyph.get("glyphCount") == 5:
                samples.append({"case": case.removesuffix(".rtb"), "emSize": glyph["emSize"],
                                "opsz": event["value"]})
    values = {s["opsz"] for s in samples}
    if len(values) != 1 or not samples:
        raise ValueError("Missing or conflicting text-input optical-size observations")
    return {"sourceSha256": trace["sourceSha256"], "logSha256": trace["logSha256"],
            "producer": trace["producer"], "status": "observed-not-certified",
            "treeSignature": signature, "values": {"input.opsz": samples[0]["opsz"], "input.family": next(iter(fonts))}, "observations": samples}


if __name__ == "__main__":
    root = Path(__file__).parents[1] / "cortex-redmond"
    trace = json.loads(gzip.decompress((root / "native-input-drawcalls.json.gz").read_bytes()))
    probe = json.loads(gzip.decompress((root / "native-input-tree.json.gz").read_bytes()))
    (root / "type.json").write_text(json.dumps(derive(trace, probe), indent=2) + "\n")
