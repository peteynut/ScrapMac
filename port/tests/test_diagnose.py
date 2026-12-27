"""No game required. Times are microseconds on a shared synthetic clock."""
import io
from pathlib import Path
import sys
import unittest
from contextlib import redirect_stdout

sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'timing'))
import diagnose

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'scripts'))
import host_cursor
import frame_phases


def cpu(n, a, b):
    fields = ' '.join(f'{k}_us=0' for k in diagnose.FIELDS)
    return (f'[cpu] n={n} start_us={a} end_us={b} duration_us={b-a} '
            f'gate_fps=300.0 gate_count=0 cursor_sets=0 {fields}\n')


def frame(a,b):
    return (f'[frame] start_us={a} end_us={b} duration_us={b-a} '
            f'submit_us={a-10} gpu_start_us={a+10} gpu_end_us={a+3000}\n')


class Diagnostics(unittest.TestCase):
    def test_correlate(self):
        data = diagnose.parse([cpu(1,100,10100), cpu(2,10100,36651),
                               frame(10100,36651), frame(100,10100),
                               '[shader] kind=render start_us=500 end_us=700 duration_us=200 ok=1\n',
                               '[frame] start_us=10\n','[cpu] n=7', 'unrelated text\n'])
        c,f,s=diagnose.select(data,2,2)
        self.assertEqual((len(c),len(f),len(s)),(1,1,0))
        self.assertEqual(next(diagnose.pairs(data['frame']))['gpu'],2990)
        result=io.StringIO()
        with redirect_stdout(result):
            diagnose.report(data,2)
        self.assertIn('1 intervals, 0 overlap a call, 1 including 33 ms',result.getvalue())
        self.assertIn('1 with GPU end ≥5 ms',result.getvalue())
        with self.assertRaises(ValueError):
            diagnose.select(data,3)

    def test_gaps_and_nested_intervals(self):
        check=diagnose.shader_index([dict(start_us=10,end_us=100),dict(start_us=20,end_us=22)])
        self.assertTrue(check(dict(start_us=30,end_us=31)))
        self.assertFalse(check(dict(start_us=100,end_us=120)))
        self.assertFalse(check(dict(start_us=8,end_us=10)))
        f=diagnose.parse([frame(10,20),frame(30,40)])
        self.assertFalse(list(diagnose.pairs(f['frame'])))
        self.assertEqual(diagnose.rank(list(range(1,101)),99),99)

    def test_cursor_guard(self):
        source='\n'.join([host_cursor.STATE,host_cursor.REQUEST,host_cursor.MOVE])
        transformed=host_cursor.prepare(source)
        self.assertIn('currentCursor] == current_cursor',transformed)
        self.assertIn('NSPointInRect',transformed)
        self.assertIn('if (!unchanged)',transformed)
        self.assertNotIn('event.timestamp',transformed)
        for invalid in (source+host_cursor.MOVE, transformed, 'missing'):
            with self.assertRaises(ValueError):
                host_cursor.prepare(invalid)

    def test_concurrent_pipelines(self):
        calls=[dict(duration_us=500,end_us=505),dict(duration_us=9000,end_us=13000),
               dict(duration_us=11000,end_us=14000),dict(duration_us=15000,end_us=21000)]
        events=list(diagnose.slow_calls(calls,[dict(submit_us=15000),dict(submit_us=10000)]))
        self.assertEqual([s['end_us'] for s,f in events],[13000,14000])
        self.assertEqual([f['submit_us'] for s,f in events],[15000,15000])

    def test_phase_probes_reject_unknown_code(self):
        with self.assertRaises(ValueError):
            frame_phases.prepare('void F_1402e7410(CPU *c) {\n}\n')


if __name__ == '__main__':
    unittest.main()
