# SPDX-License-Identifier: MIT
import importlib.util
import json
import gzip
import hashlib
import tarfile
import tempfile
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).parents[1]
sys.path.insert(0, str(ROOT / "tools"))


def module(name):
    spec = importlib.util.spec_from_file_location(name, ROOT / "tools" / (name + ".py"))
    loaded = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(loaded)
    return loaded


class PipelineTests(unittest.TestCase):
    def test_native_baseline_provenance_and_source_identity(self):
        with tarfile.open(ROOT / "cortex-redmond/native-buttons.tar.gz", "r:gz") as archive:
            manifest = json.load(archive.extractfile("manifest.json"))
            self.assertEqual(manifest["status"], "captured-not-certified")
            for name, digest in manifest["files"].items():
                self.assertEqual(hashlib.sha256(archive.extractfile(name).read()).hexdigest(), digest)
            for name, digest in manifest["referenceSources"].items():
                self.assertEqual(hashlib.sha256(archive.extractfile("reference-source/" + name).read()).hexdigest(), digest)

    def test_round3_baseline_manifest(self):
        with tarfile.open(ROOT / "cortex-redmond/native-round3.tar.gz", "r:gz") as archive:
            manifest = json.load(archive.extractfile("manifest.json"))
            self.assertEqual(manifest["status"], "captured-not-certified")
            self.assertEqual(manifest["coordinates"], 180)
            self.assertEqual(manifest["nativeCaptures"], 132)
            for name, digest in manifest["files"].items():
                self.assertEqual(hashlib.sha256(archive.extractfile(name).read()).hexdigest(), digest)

    def test_elevation_brushes_are_generated_from_native_resources(self):
        spec = json.loads(gzip.decompress((ROOT / "cortex-redmond/native-definition.json.gz").read_bytes()))
        brushes = json.loads((ROOT / "cortex-redmond/brushes.json").read_text())
        self.assertEqual(brushes, module("derive_brushes").derive(spec))
        self.assertTrue(brushes["themes"]["light"]["control"]["reverseY"])
        self.assertFalse(brushes["themes"]["dark"]["control"]["reverseY"])
        self.assertEqual(brushes["backgroundSizing"],
                         {"control": "InnerBorderEdge", "accent": "OuterBorderEdge"})

    def test_ambiguous_and_cyclic_native_resources_fail(self):
        derive = module("derive_brushes")
        entry = {"key": "A", "theme": "Light", "definition": {"value": "{StaticResource A}"}}
        with self.assertRaisesRegex(ValueError, "Cyclic"):
            derive.color({"resources": [entry]}, "{StaticResource A}", "Light")
        with self.assertRaisesRegex(ValueError, "Ambiguous"):
            derive.resource({"resources": [entry, entry]}, "A", "Light")

    def test_trace_join_rejects_changed_or_unidentified_producers(self):
        trace = module("join_trace")
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            log = folder / "trace.jsonl"
            with self.assertRaisesRegex(ValueError, "Missing"):
                trace.verified_producer(log, folder)
            names = ("WinuiRef.dll", "Microsoft.ui.xaml.dll", "ooidget_winui_trace.dll")
            for name in names: (folder / name).write_bytes(name.encode())
            declared = {name: trace.digest(folder / name) for name in names}
            Path(str(log) + ".producer.json").write_text(json.dumps({"files": declared}))
            self.assertEqual(trace.verified_producer(log, folder), declared)
            (folder / names[0]).write_bytes(b"new build")
            with self.assertRaisesRegex(ValueError, "changed"):
                trace.verified_producer(log, folder)

    def test_check_shape_is_rederived_from_mit_source(self):
        source = gzip.decompress((ROOT / "cortex-redmond/AnimatedAcceptVisualSource.cpp.gz").read_bytes())
        spec = json.loads(gzip.decompress((ROOT / "cortex-redmond/native-definition.json.gz").read_bytes()))
        derive = module("derive_glyph")
        self.assertEqual(derive.derive(source, spec), json.loads((ROOT / "cortex-redmond/glyph.json").read_text()))
        with self.assertRaises(ValueError): derive.derive(b"unsupported source revision", spec)

    def test_text_input_optical_size_is_derived_from_owned_glyph_runs(self):
        trace = json.loads(gzip.decompress((ROOT / "cortex-redmond/native-input-drawcalls.json.gz").read_bytes()))
        derive = module("derive_type")
        probe = json.loads(gzip.decompress((ROOT / "cortex-redmond/native-input-tree.json.gz").read_bytes()))
        actual = derive.derive(trace, probe)
        self.assertEqual(actual, json.loads((ROOT / "cortex-redmond/type.json").read_text()))
        self.assertTrue(actual["observations"])
        self.assertTrue(all(s["case"].startswith("textbox.") for s in actual["observations"]))
        with self.assertRaisesRegex(ValueError, "Missing"):
            derive.derive(dict(trace, events=[]), probe)
        corrupt = dict(trace, events=trace["events"] + [
            {"event": "case", "thread": -1, "case": "textbox.normal.Light.1.rtb"},
            {"event": "glyph-run", "thread": -1, "glyphCount": 5, "emSize": 14},
            {"event": "font-axis", "thread": -1, "tag": derive.OPSZ, "value": 999}])
        with self.assertRaisesRegex(ValueError, "conflicting"):
            derive.derive(corrupt, probe)

    def test_control_parts_and_geometry_are_rederived_from_templates(self):
        spec = json.loads(gzip.decompress((ROOT / "cortex-redmond/native-definition.json.gz").read_bytes()))
        derive = module("derive_controls")
        self.assertEqual(json.loads((ROOT / "cortex-redmond/controls.json").read_text()), derive.derive(spec))
        self.assertEqual(json.loads((ROOT / "cortex-redmond/geometry.json").read_text()), derive.geometry(spec))
        check = derive.control(spec, "DefaultCheckBoxStyle")
        self.assertEqual(check["parts"]["ContentPresenter"]["properties"]["Margin"], "{TemplateBinding Padding}")
        self.assertIn("CheckedPressed", check["states"])
        self.assertEqual(derive.geometry(spec)["values"]["check.padding"], [8, 5, 0, 0])

    def test_round3_profile_preserves_variants_and_dpi(self):
        rows = list(module("matrix").cases("round3"))
        self.assertEqual(len(rows), 180)
        self.assertEqual(len({r["id"] for r in rows}), len(rows))
        self.assertEqual({r["scale"] for r in rows}, {1, 1.5})
        self.assertEqual({r["theme"] for r in rows}, {"Light", "Dark"})
        checked = [r for r in rows if r["role"] == "checkbox-checked"]
        self.assertTrue(all(r["input"]["checked"] for r in checked))
        self.assertEqual({r["state"] for r in checked},
                         {"normal", "hover", "pressed", "focused", "disabled"})
        with self.assertRaises(ValueError): module("matrix").cases("unknown")
        limits = json.loads((ROOT / "cortex-redmond/thresholds.json").read_text())
        with tempfile.TemporaryDirectory() as folder:
            results = module("gate").evaluate(Path(folder), [], limits, "round3")
        self.assertEqual(len(results), 180)
        self.assertTrue(all(r["status"] == "failed" for r in results))

    def test_empty_fidelity_matrix_fails_every_coordinate(self):
        gate = module("gate")
        limits = json.loads((ROOT / "cortex-redmond/thresholds.json").read_text())
        with tempfile.TemporaryDirectory() as folder:
            results = gate.evaluate(Path(folder), [], limits)
        self.assertEqual(len(results), 648)
        self.assertTrue(all(r["status"] == "failed" for r in results))
        with self.assertRaisesRegex(ValueError, "duplicated"):
            gate.evaluate(Path("."), [{"id": "button-default.normal.Light.1"}] * 2, limits)

    def test_geometry_rejects_nan_boolean_and_unpaired_values(self):
        gate = module("gate")
        limits = {"required": ["bounds"], "maxAbsoluteError": 0.5}
        for native, actual in (([float("nan")], [0]), ([True], [1]), ([0], []), ([0], [0.51])):
            self.assertTrue(gate.checked_geometry({"bounds": {"native": native, "ooidget": actual}}, limits))
        self.assertFalse(gate.checked_geometry({"bounds": {"native": [0], "ooidget": [0.5]}}, limits))

    def test_pixel_success_alone_does_not_certify_fidelity(self):
        gate = module("gate")
        limits = json.loads((ROOT / "cortex-redmond/thresholds.json").read_text())
        failures = gate.checked_evidence({}, limits)
        self.assertTrue(any("geometry" in f for f in failures))
        self.assertTrue(any("colors" in f for f in failures))
        self.assertTrue(any("keyboard" in f for f in failures))

    def test_incomplete_or_failed_trace_is_not_evidence(self):
        trace = module("join_trace")
        events = [{"event": "trace-start", "hookStatus": 0},
                  {"event": "fill-geometry"}, {"event": "glyph-run"}, {"event": "arc"},
                  {"event": "trace-stop", "truncated": False}]
        self.assertEqual(trace.validate(events)["glyph-run"], 1)
        for broken in (events[:-1], [], [dict(e, truncated=True) if e["event"] == "trace-stop" else e for e in events],
                       [dict(e, hookStatus=-1) if e["event"] == "trace-start" else e for e in events]):
            with self.assertRaises(ValueError):
                trace.validate(broken)

    def test_optical_axes_are_bound_to_the_correct_glyph_thread(self):
        type_check = module("check_type")
        tokens = {"winui": {"type": {"body": {"$value": 14}, "opszPerPx": {"$value": 0.75}}}}
        trace = {"events": [{"event": "glyph-run", "thread": 1, "emSize": 14},
                            {"event": "glyph-run", "thread": 2, "emSize": 12},
                            {"event": "font-axis", "thread": 1, "tag": type_check.OPSZ, "value": 10.5},
                            {"event": "font-axis", "thread": 2, "tag": type_check.OPSZ, "value": 9}]}
        samples = type_check.check(trace, tokens)
        self.assertEqual(len(samples), 1)
        self.assertTrue(samples[0]["equal"])
        trace["events"][2]["value"] = 11
        self.assertFalse(type_check.check(trace, tokens)[0]["equal"])
        with self.assertRaises(ValueError):
            type_check.check({"events": []}, tokens)

    def test_multiscale_probes_keep_provenance_and_never_claim_certification(self):
        with tarfile.open(ROOT / "cortex-redmond/native-button-probes.tar.gz", "r:gz") as archive:
            manifest = json.load(archive.extractfile("manifest.json"))
            self.assertEqual(manifest["status"], "captured-not-certified")
            self.assertEqual(manifest["samples"], 48)
            for name, digest in manifest["files"].items():
                self.assertEqual(hashlib.sha256(archive.extractfile(name).read()).hexdigest(), digest)
            cases = [name for name in manifest["files"] if name.endswith(".case.json")]
            self.assertEqual(len(cases), 48)
            for name in cases:
                content = archive.extractfile(name).read().decode("utf-8-sig")
                origin = json.load(archive.extractfile(name.removesuffix(".case.json") + ".provenance.json"))
                expected = hashlib.sha256((origin["referenceExecutableSha256"] + origin["nativeRuntimeSha256"] + content).encode()).hexdigest().upper()
                self.assertEqual(origin["signature"], expected)
                self.assertEqual(origin["capture"]["actualRasterizationScale"], json.loads(content).get("scale", 1))
                self.assertTrue(origin["visualStateVerified"])
        tokens = json.loads((ROOT.parent / "kit/winui.tokens.json").read_text())
        for scale in (100, 200):
            trace = json.loads(gzip.decompress((ROOT / f"cortex-redmond/native-drawcalls-{scale}.json.gz").read_bytes()))
            module("join_trace").validate(trace["events"])
            for name, digest in trace["producer"].items():
                self.assertEqual(digest, manifest["producer"][name])
            self.assertTrue(all(r["equal"] for r in module("check_type").check(trace, tokens)))

    def test_native_geometry_bindings(self):
        spec = json.loads(gzip.decompress((ROOT / "cortex-redmond/native-definition.json.gz").read_bytes()))
        tokens = json.loads((ROOT.parent / "kit/winui.tokens.json").read_text())
        self.assertTrue(all(r["equal"] for r in module("check_tokens").check(spec, tokens)))

    def test_resource_scope_and_storyboards_survive(self):
        xml = """<ResourceDictionary xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
        <ResourceDictionary.ThemeDictionaries>
        <ResourceDictionary x:Key="Light"><Double x:Key="A">4</Double></ResourceDictionary>
        <ResourceDictionary x:Key="Default"><Double x:Key="A">8</Double></ResourceDictionary>
        </ResourceDictionary.ThemeDictionaries>
        <Style TargetType="Button"><Setter Property="Tag" Value="{ThemeResource A}"/>
        <VisualState x:Name="PointerOver"><Storyboard><DoubleAnimation Duration="0:0:0.167"
        To="1"/></Storyboard></VisualState></Style></ResourceDictionary>"""
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "theme.xaml"
            path.write_text(xml)
            result = module("extract").extract(path, "fixture")
        values = {(r["theme"], r["definition"]["value"]) for r in result["resources"]}
        self.assertEqual(values, {("Light", "4"), ("Default", "8")})
        self.assertIn("0:0:0.167", json.dumps(result["controls"]["button"]["styles"]))
        self.assertEqual(result["controls"]["tabs"]["status"], "missing")

    def test_alias_dependencies_are_not_lost(self):
        extract = module("extract")
        self.assertEqual(extract.references({
            "type": "StaticResource", "attributes": {"ResourceKey": "ExternalBrush"}
        }), {"ExternalBrush"})

    def test_derived_metrics_cannot_drift(self):
        spec = json.loads(gzip.decompress((ROOT / "cortex-redmond/native-definition.json.gz").read_bytes()))
        metrics = json.loads((ROOT / "cortex-redmond/metrics.json").read_text())
        tokens = json.loads((ROOT.parent / "kit/winui.tokens.json").read_text())
        expected = {r["token"].removeprefix("winui."): r["native"]
                    for r in module("check_tokens").check(spec, tokens)}
        self.assertEqual(metrics["values"], expected)
        self.assertEqual(metrics["sourceSha256"], spec["provenance"]["sha256"])
        family = tokens["winui"]["type"]["family"]["$value"]
        self.assertLess(family.index("Segoe UI Variable Text"), family.index("Selawik"))

    def test_pixel_shift_is_not_excused(self):
        measure = module("measure")
        a = [0] * (16 * 16 * 3)
        b = a.copy()
        for channel in range(3):
            a[(8 * 16 + 8) * 3 + channel] = 255
            b[(8 * 16 + 9) * 3 + channel] = 255
        result = measure.metrics(a, b, 16, 16)
        self.assertEqual(result["max"], 255)
        self.assertLess(result["ssim"], 0.98)

    def test_identical_pixels_and_malformed_capture(self):
        measure = module("measure")
        pixels = [42] * (10 * 10 * 3)
        self.assertEqual(measure.metrics(pixels, pixels, 10, 10),
                         {"mean": 0, "max": 0, "ssim": 1})
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "broken.bgra"
            path.write_bytes(bytes(8))
            with self.assertRaises(ValueError):
                measure.read_bgra(path)

    def test_colour_comparison_includes_alpha(self):
        colors = module("compare_colors")
        self.assertEqual(colors.difference("#ffffff", "#ffffffff", "#202020")["deltaE76"], 0)
        delta = colors.difference("#000000", "#ffffff", "#ffffff")["deltaE76"]
        self.assertAlmostEqual(delta, 100, places=3)
        self.assertFalse(colors.difference("#ffffff80", "#ffffff", "#202020")["rgbaEqual"])

    def test_stale_runtime_cannot_be_joined(self):
        joiner = module("join_runtime")
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "a.case.json").write_text('{"component":"winui_button","state":{}}')
            (root / "a.ref.json").write_text("[]")
            provenance = {"referenceExecutableSha256": "A", "nativeRuntimeSha256": "B", "signature": "wrong", "visualStateVerified": True}
            (root / "a.provenance.json").write_text(json.dumps(provenance))
            with self.assertRaisesRegex(ValueError, "Stale native capture"):
                joiner.join(root, {})

    def test_matrix_has_no_silent_omissions(self):
        rows = list(module("matrix").cases())
        self.assertEqual(len(rows), 648)
        self.assertEqual(len({r["id"] for r in rows}), len(rows))
        self.assertTrue(all(r["status"] == "missing" for r in rows))


if __name__ == "__main__":
    unittest.main()
