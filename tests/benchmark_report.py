"""Synthetic controls for the release performance comparison."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from compare_benchmark import compare, read


class BenchmarkReport(unittest.TestCase):
    def test_report(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "report.csv"
            lines = ["instances,rate,block,workload,editors,blocks,wall_us,cpu_us,rss_bytes,late,peak"]
            for n in (1, 4, 8, 16):
                for rate in (44100, 48000, 96000):
                    for size in (64, 128, 256, 512):
                        lines.append(f"{n},{rate},{size},piano,0,20,80,75,4096,0,0.25")
                for name in ("idle", "dense", "rhythm", "P38", "piano"):
                    lines.append(f"{n},48000,256,{name},{n if name == 'piano' else 0},20,80,75,4096,0,0.25")
            def parse(rows):
                path.write_text("\n".join(rows), encoding="utf-8")
                return read(path)
            base = parse(lines)
            self.assertEqual(len(base), 68)
            slow = parse([line.replace(",75,", ",150,") for line in lines])
            self.assertTrue(all(case[1] == 1 for case in compare([base], [slow])))
            self.assertRaises(ValueError, parse, lines[:-1])
            self.assertRaises(ValueError, parse, lines + lines[-1:])
            for value in ("nan", "0"):
                self.assertRaises(ValueError, parse, lines[:-1] + [lines[-1].replace("0.25", value)])
            changed = parse(lines[:-1] + [lines[-1].replace("0.25", "0.5")])
            self.assertRaises(ValueError, compare, [base], [changed])


if __name__ == "__main__":
    unittest.main()
