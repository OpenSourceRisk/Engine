#!/usr/bin/env python

from pathlib import Path
import sys

script_dir = Path(__file__).parent
sys.path.append(str(script_dir.parent))
from ore_examples_helper import OreExample  # noqa

oreex = OreExample(sys.argv[1] if len(sys.argv)>1 else False)

print("+-----------------------------------------------------+")
print("| Curve Building from FX Swaps and Forwards           |")
print("+-----------------------------------------------------+")

oreex.print_headline("Run ORE FX Swap Forward examples")
oreex.run("Input/FxSwapForward/2026-06-16/ore_usd_legacy_fx_conv.xml")
oreex.run("Input/FxSwapForward/2026-06-16/ore_usd_new_fx_conv.xml")
oreex.run("Input/FxSwapForward/2026-06-16/ore_usd_legacy_fx_conv_outrights.xml")
oreex.run("Input/FxSwapForward/2026-06-16/ore_usd_new_fx_conv_outrights.xml")
oreex.run("Input/FxSwapForward/2026-06-16/ore_usd_legacy_fx_conv_mixed.xml")
oreex.run("Input/FxSwapForward/2026-06-16/ore_usd_new_fx_conv_mixed.xml")
