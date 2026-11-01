#!/usr/bin/env python

import sys
from pathlib import Path

sys.path.append(str(Path(__file__).resolve().parent.parent))
from ore_examples_helper import OreExample

oreex = OreExample(sys.argv[1] if len(sys.argv) > 1 else False)
oreex.print_headline("Vanilla swap cashflow cube: classic MC")
oreex.run("Input/ore_swap_cashflows_mc.xml")
