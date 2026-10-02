#!/usr/bin/env python

import glob
import os
import sys
sys.path.append('../')
from ore_examples_helper import OreExample

oreex = OreExample(sys.argv[1] if len(sys.argv)>1 else False)

print("+-----------------------------------------------------+")
print("| AMC: Bechnmark AMC vs Classic                       |")
print("+-----------------------------------------------------+")

# Legacy example 39

oreex.print_headline("Run ORE to produce AMC exposure")
oreex.run("Input/ore_amc.xml")

oreex.print_headline("Plot results: Simulated exposure")

oreex.setup_plot("amc_vanillaswap_eur")
oreex.plot("amc/exposure_trade_Swap_EUR.csv", 2, 3, 'b', "AMC Vanilla Swap EUR EPE")
oreex.plot("amc/exposure_trade_Swap_EUR.csv", 2, 4, 'r', "AMC Vanilla Swap EUR ENE")
oreex.decorate_plot(title="Simulated exposure for 20y EUR Payer Swap")
oreex.save_plot_to_file()

oreex.setup_plot("amc_vanillaswap_usd")
oreex.plot("amc/exposure_trade_Swap_USD.csv", 2, 3, 'b', "AMC Vanilla Swap USD EPE")
oreex.plot("amc/exposure_trade_Swap_USD.csv", 2, 4, 'r', "AMC Vanilla Swap USD ENE")
oreex.decorate_plot(title="Simulated exposure for 20y EUR Payer Swap")
oreex.save_plot_to_file()
