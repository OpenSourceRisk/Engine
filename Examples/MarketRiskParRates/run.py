#!/usr/bin/env python

import sys
from pathlib import Path
sys.path.append(str(Path(__file__).resolve().parent.parent))
from ore_examples_helper import run_scripts  # noqa

cases = [
    "Input/Sensi/NonPar/run.py",
    "Input/Sensi/PointwiseLinked/run.py",
    "Input/Sensi/PointwiseLinkedMultiThreaded/run.py",
    "Input/Sensi/PointwiseLinkedSensiTemplate/run.py",
    "Input/Sensi/PointwiseUnlinked/run.py",
    "Input/Sensi/ParConverted/run.py",
    "Input/Sensi/PointwiseRedefined/run.py",
    "Input/Sensi/Mixed/run.py",
    "Input/Sensi/FutureConvAdjOriginalCurves/run.py",
    "Input/Sensi/FutureConvAdjRedefinedCurves/run.py",
    "Input/Stress/OriginalCurves/run.py",
    "Input/Stress/OriginalCurvesMultiThreaded/run.py",
    "Input/Stress/RedefinedCurves/run.py"
]

sys.exit(run_scripts(cases))
