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
# Following dates chosen because 19 Jun 2026 was a US settlement holiday.
# The tests check how FX swap and forward quotes dates behave approaching and on 19 Jun 2026 for a number of pairs.
# There are standard pairs EUR/USD, USD/CHF (T+2), USD/CAD (T+1). Also pairs with some special conventions i.e.
# USD/MXN: T+2, USD intervening holidays delay value date which is the case for all South American pairs
# USD/ILS: T+2, ILS intervening holidays do not delay the value date (generally non-USD holidays do delay it)
# USD/AED: T+2, AED is one of the currencies that used to have Friday Saturday weekend. Check this here also.
# Legacy and new are identical for 2026-06-16 and 2026-06-17.
oreex.run("Input/FxSwapForward/2026-06-16/ore_legacy_fx_conv.xml")
oreex.run("Input/FxSwapForward/2026-06-16/ore_new_fx_conv.xml")
oreex.run("Input/FxSwapForward/2026-06-16/ore_legacy_fx_conv_outrights.xml")
oreex.run("Input/FxSwapForward/2026-06-16/ore_new_fx_conv_outrights.xml")
oreex.run("Input/FxSwapForward/2026-06-16/ore_legacy_fx_conv_mixed.xml")
oreex.run("Input/FxSwapForward/2026-06-16/ore_new_fx_conv_mixed.xml")
oreex.run("Input/FxSwapForward/2026-06-17/ore_legacy_fx_conv.xml")
oreex.run("Input/FxSwapForward/2026-06-17/ore_new_fx_conv.xml")
# Holidays mean that legacy FX conventions give incorrect dates and results whereas new FX conventions are correct.
oreex.run("Input/FxSwapForward/2026-06-18/ore_legacy_fx_conv.xml")
oreex.run("Input/FxSwapForward/2026-06-18/ore_new_fx_conv.xml")
# Holidays mean that legacy FX conventions give incorrect dates and results whereas new FX conventions are correct.
oreex.run("Input/FxSwapForward/2026-06-19/ore_legacy_fx_conv.xml")
oreex.run("Input/FxSwapForward/2026-06-19/ore_new_fx_conv.xml")
# 21 May 2026: to test USD/ILS. Fri 22 May 2026 is ILS holiday and Mon 25 May 2026 is USD holiday.
# Legacy FX conventions give incorrect dates whereas new FX conventions give correct dates.
oreex.run("Input/FxSwapForward/2026-05-21/ore_legacy_fx_conv.xml")
oreex.run("Input/FxSwapForward/2026-05-21/ore_new_fx_conv.xml")
# 30 Jun 2026: to test EUR/CAD, 1 Jul 2026 is a CAD holiday.
# Legacy FX conventions give incorrect dates whereas new FX conventions give correct dates.
oreex.run("Input/FxSwapForward/2026-06-30/ore_legacy_fx_conv.xml")
oreex.run("Input/FxSwapForward/2026-06-30/ore_new_fx_conv.xml")
