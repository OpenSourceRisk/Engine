#!/usr/bin/env python

import sys
sys.path.append('../')
from ore_examples_helper import OreExample
import pca
import os

oreex = OreExample(sys.argv[1] if len(sys.argv)>1 else False)

print("+--------------------------------------------------+")
print("| Exposure: QG 2f                                  |")
print("+--------------------------------------------------+")

oreex.print_headline("Run ORE to produce NPV cube and exposures for Cross Currency Swaps")
oreex.run("Input/ore_qg2f.xml")

oreex.print_headline("Plot Cross Currency Swap results")
oreex.setup_plot("exposure_2g2f_ccswap")
oreex.plot("qg2f/exposure_trade_Swap_5.csv", 2, 3, 'b', "EPE Swap")
oreex.plot("qg2f/exposure_trade_Swap_5.csv", 2, 4, 'r', "ENE Swap")
oreex.decorate_plot(title="Exposures under QG2F")
oreex.save_plot_to_file()
