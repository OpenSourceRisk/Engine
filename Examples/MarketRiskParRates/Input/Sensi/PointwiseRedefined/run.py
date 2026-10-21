#!/usr/bin/env python

import os
import sys
from pathlib import Path

# example_root is `MarketRiskParRates` directory. Change directory to there.
example_root = Path(__file__).resolve().parents[3]
os.chdir(example_root)

# Import from `ore_examples_helper`.
sys.path.append(str(example_root.parent))
from ore_examples_helper import OreExample  # noqa

oreex = OreExample(sys.argv[1] if len(sys.argv)>1 else False)
oreex.print_headline("ORE - Pointwise Redefined Example")
oreex.run("Input/Sensi/PointwiseRedefined/ore.xml")
oreex.run("Input/Sensi/PointwiseRedefined/ore_defer.xml")
# The following two run but they time out the SWIG examples and are not sensible for sensitivities in any case.
# oreex.run("Input/Sensi/PointwiseRedefined/ore_disable.xml")
# oreex.run("Input/Sensi/PointwiseRedefined/ore_unregister.xml")
