"""Check launch results and timing with isolated fixtures only."""
from pathlib import Path
import sys
import tempfile
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
import launch
import status


class Session(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.host = self.root/'Library/Logs/ScrapMechanic-recomp.log'
        self.game = self.root/'game/Logs/game-example.log'
        for file in (self.host, self.game):
            file.parent.mkdir(parents=True)
        self.host.write_text('[ucrt] exit(1096893704)\n')
        self.game.write_text('Shutting down...')

    def test_clean_exit_only(self):
        self.assertEqual(launch.result_code(8, self.root, 0), 0)
        self.assertEqual(launch.result_code(-11, self.root, 0), 139)
        self.assertEqual(launch.result_code(1, self.root, 0), 1)
        self.assertEqual(launch.result_code(8, self.root, time.time_ns()+1000000000), 8)

    def test_missing_or_partial_shutdown(self):
        self.host.write_text('[ucrt] exit(8)')
        self.assertEqual(launch.result_code(8, self.root, 0), 8)
        self.host.write_text('[ucrt] exit(1096893704)')
        self.game.write_text('Stop state: Game')
        self.assertEqual(launch.result_code(8, self.root, 0), 8)

    def test_independent_samples(self):
        self.assertIn('No frame samples', status.timing(self.root))
        sample = '[submit] 100.0 FPS | median 8.0 ms | p95 22.0 ms | p99 31.2 ms\n'
        self.host.write_text(sample)
        self.assertNotIn('Display', status.timing(self.root))
        self.host.write_text(sample + '[timing] 95.1 FPS | median 8.8 ms | p95 21.1 ms | p99 29.1 ms | dropped 0\n')
        self.assertIn('Display 95.1 fps', status.timing(self.root))
        self.assertIn('Game 100.0 fps', status.timing(self.root))


if __name__ == '__main__':
    unittest.main()
