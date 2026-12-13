import unittest
import re
from pathlib import Path
from frame_stats import distribution,frame_stats
from run_checks import CASES,KNOWN,EXPLORATION,launch,matches_baseline_failure


class ValidationTests(unittest.TestCase):
    def test_baseline_membership(self):
        self.assertEqual(len(CASES),len(set(CASES)))
        self.assertTrue({"combat-reload", "exploration-tests", "render-benchmark-release",
                         "terrain-tests", "monitoring", "runtime-assets"} <= set(CASES))
        self.assertTrue(KNOWN.keys()<=set(CASES))

    def test_exploration_dispatch(self):
        root = Path(__file__).resolve().parents[1]
        source = (root / "tests/ExplorationTests.cpp").read_text(encoding="utf-8")
        modes = set(re.findall(r'std::strcmp\(argv\[1\],"--([\w-]+)"\)', source))
        # These two are inspection commands requiring a user-selected input.
        self.assertEqual(modes - {"house-candidate", "village-route"}, set(EXPLORATION))
        for name in EXPLORATION:
            with self.subTest(name=name):
                command, cwd, _, _ = launch(name, root, root, {"exploration-tests"})
                self.assertEqual(cwd, root)
                self.assertEqual(command[1], "--"+name)
                if 'argc>=3 && std::strcmp(argv[1],"--'+name+'")' in source:
                    self.assertTrue(command[2:] and all(x.isdigit() for x in command[2:]))

    def test_known_failure_requires_matching_evidence(self):
        mismatch=KNOWN["asset-audit"]
        marker="ValueError: Export/runtime geometry differs:\n"
        self.assertTrue(matches_baseline_failure("asset-audit",marker+mismatch))
        self.assertFalse(matches_baseline_failure("asset-audit",marker+"another model\n"+mismatch))
        self.assertFalse(matches_baseline_failure("compact-world",KNOWN["compact-world"]))

    def test_tail_keeps_single_long_frame(self):
        rows=[{"seconds":n*.010} for n in range(100)]+[{"seconds":1.290}]
        s=frame_stats(rows)
        self.assertAlmostEqual(s["low1_fps"],1000/300)
        self.assertAlmostEqual(s["p99_ms"],10)
        self.assertAlmostEqual(s["maximum"],300)
        self.assertEqual(s["over_ms"]["250"],1)
        self.assertEqual(distribution([3,1,2])["median"],2)
        with self.assertRaises(ValueError):
            frame_stats([{"seconds":1},{"seconds":1}])

if __name__=="__main__":
    unittest.main()
