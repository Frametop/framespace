"""Run the two released apps only on the private headless benchmark socket."""
from pathlib import Path
import sys
root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / 'tests'))
import bench_quality
bench_quality.apps.SPACE = root / 'runtime/build/vrs/framespace-lab'
bench_quality.trial('focus', False)
