#!/usr/bin/env python

import sys
sys.path.append('../')
from ore_examples_helper import OreExample

oreex = OreExample(sys.argv[1] if len(sys.argv)>1 else False)

print("+--------------------------------------------------+")
print("| Exposure: Commodity 2-factor                     |")
print("+--------------------------------------------------+")

# Legacy Example 24

oreex.run("Input/ore_commodity_2f.xml")
oreex.run("Input/ore_commodity_2f_periodic_seasonality.xml")
oreex.setup_plot("exposure_commodity_andersen2f")
oreex.plot("commodity/2F/exposure_trade_Commodity_Forward_11.csv", 2, 3, 'r', "Forward EPE")
oreex.plot("commodity/2F/exposure_trade_Commodity_Option_11.csv", 2, 3, 'g', "Option EPE")
oreex.plot("commodity/2F/exposure_trade_Commodity_Swap_fix_flt_c1_c3.csv", 2, 3, 'b', "Swap fix_float EPE")
oreex.decorate_plot(title="Commodity Derivatives Exposure")
oreex.save_plot_to_file()
