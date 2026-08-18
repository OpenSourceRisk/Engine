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

oreex.print_headline("Run ORE to produce NPVs of benchmark swaptions")
oreex.run("Input/ore_qg2f_npv.xml")

oreex.print_headline("Run ORE to produce NPV cube and exposures for Cross Currency Swaps")
oreex.run("Input/ore_qg2f.xml")
