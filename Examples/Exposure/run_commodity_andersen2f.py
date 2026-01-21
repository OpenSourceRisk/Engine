#!/usr/bin/env python

import sys
sys.path.append('../')
from ore_examples_helper import OreExample

oreex = OreExample(sys.argv[1] if len(sys.argv)>1 else False)

print("+--------------------------------------------------+")
print("| Exposure: Commodity 2-factor                     |")
print("+--------------------------------------------------+")

# Legacy Example 24

oreex.run("Input/ore_commodity_andersen2f.xml")
oreex.setup_plot("exposure_commodity_andersen2f")
oreex.plot("commodity/exposure_trade_CommodityForward.csv", 2, 3, 'r', "Forward EPE")
oreex.plot("commodity/exposure_trade_CommodityOption.csv", 2, 3, 'g', "Option EPE")
oreex.plot("commodity/exposure_trade_CommoditySwap.csv", 2, 3, 'b', "Swap EPE")
oreex.decorate_plot(title="Commodity Derivatives Exposure")
oreex.save_plot_to_file()
