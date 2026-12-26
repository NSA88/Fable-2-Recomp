"""Exercise patch integrity using synthetic bodies, without a game image."""
import importlib.util
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

_spec = importlib.util.spec_from_file_location(
    "n8_lod", Path(__file__).resolve().parents[2] / "tools/n8_lod.py")
lod = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(lod)


def digest(s):
    return lod.sha256(s.encode()).hexdigest()


class TestLodFrame(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.file = lod._path(self.root, 0)
        self.helper = lod._path(self.root, 1)
        leaf = ("DEFINE_REX_FUNC(leaf) {\n\tREX_FUNC_PROLOGUE();\n"
                "\tobserve();\n\treturn;\n}")
        self.helper.write_bytes(leaf.encode())
        self.original = "DEFINE_REX_FUNC(test) {\n\tleaf(ctx, base);\n}"
        self.file.write_bytes(self.original.encode())
        expected = ("DEFINE_REX_FUNC(test) {\n\tif (fable2::lod::InlineFrame()) {\n"
                    "\t\tobserve();\n\t} else {\n\t\tleaf(ctx, base);\n\t}\n}")
        self.patched = lod._INCLUDE + expected
        changes = patch.multiple(lod, _TARGET=(0, "test", digest(self.original)),
                                 _HELPERS=((1, "leaf", digest(leaf)),), _AFTER=digest(expected))
        changes.start()
        self.addCleanup(changes.stop)

    def test_round_trip(self):
        for nl in ("\n", "\r\n"):
            with self.subTest(nl=nl):
                self.file.write_bytes(self.original.replace("\n", nl).encode())
                self.assertEqual(lod.apply(self.root), 1)
                self.assertEqual(lod.apply(self.root), 0)
                self.assertEqual(self.file.read_bytes(), self.patched.replace("\n", nl).encode())

    def test_unreviewed_target_or_partial_patch(self):
        for bad in (self.original * 2, self.original.replace("leaf", "other"),
                    lod._INCLUDE + self.original, self.patched.replace("observe", "changed"),
                    self.patched.replace(lod._INCLUDE, ""), self.original.replace("\n", "\r\n", 1)):
            with self.subTest(body=bad):
                self.file.write_bytes(bad.encode())
                with self.assertRaises(ValueError):
                    lod.apply(self.root)
                self.assertEqual(self.file.read_bytes(), bad.encode())

    def test_changed_helper(self):
        self.helper.write_bytes(self.helper.read_bytes().replace(b"observe", b"changed"))
        for body in (self.original, self.patched):
            self.file.write_bytes(body.encode())
            with self.assertRaises(ValueError):
                lod.apply(self.root)
            self.assertEqual(self.file.read_bytes(), body.encode())


if __name__ == "__main__":
    unittest.main()
