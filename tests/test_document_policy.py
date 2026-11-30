"""Use path strings to test policy without creating forbidden documents."""
import importlib.util
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('policy', ROOT / 'tools/validate_docs.py')
policy = importlib.util.module_from_spec(spec)
spec.loader.exec_module(policy)


class DocumentPolicyTests(unittest.TestCase):
    def test_exact_root_exceptions(self):
        self.assertEqual(policy.violations(['README.md', 'AGENTS.md', 'data/facility-balance.json']), [])

    def test_nested_case_and_alternate_extensions(self):
        paths = ['docs/README.md', 'new.MD', 'memo.markdown', '.hidden/note.mdown', 'x.mkd', 'report.mdx', 'readme.md']
        self.assertEqual(policy.violations(paths), sorted(paths))

    def test_build_and_ignored_folders_are_not_exempt(self):
        paths = ['Release/report.md', 'artifacts/audit.md', 'temp/plan.md']
        self.assertEqual(policy.violations(paths), sorted(paths))


if __name__ == '__main__':
    unittest.main()
