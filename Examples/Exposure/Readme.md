# Exposure Examples

This folder contains a set of examples that demonstrate exposure simulation
and XVA for uncollateralised single trades across ORE's product range.

The examples can be run individually (see below) or all together (<code>python run.py</code>).

See the user guide for a discussion of each case and expected results.


## Cases demonstrating vanilla products:
- Swap with flat yield curve: <code>python run_swapflat.py</code>
- Swap with normal yield curves: <code>python run_swap.py</code>
- FRA: <code>python run_fra.py</code>
- European/American/Bermudan Swation and CallableSwap: <code>python run_swaption.py</code>
- Caps/Floors: <code>python run_capfloor.py</code>
- FX Forward and FX Option: <code>python run_fx.py</code>
- Resetting and Non-Resetting Cross Currency Swaps: <code>python run_ccs.py</code>
- Equity Forwards and Option: <code>python run_equity.py</code>
- Commodity Forward, Option, Swaption, APO: <code>python run_commodity.py</code>
- Inflation CPI and YOY Swap, the simulation is run twice using a Dodgson-Kainth and Jarrow-Yildirim model: <code>python run_inflation.py</code>
- Credit Default Swap: <code>python run_credit.py</code>


## More complex payoffs:
- Capped/Floored CMS Spread, Digital CMS Spread: <code>python run_cmsspread</code> 
- Capped CMS Spread and Digital CMS Spread with formula-based payoff (slow): <code>python run_fbc.py</code>

Further complex products will be covered in the American Monte Carlo Examples section


## Features:
- Vanilla swap cashflow cube with classic MC: <code>python run_swap_cashflows_mc.py</code>
- Vanilla swap cashflow cube with AMC: <code>python run_swap_cashflows_amc.py</code>
- Long-term simulation with and without horizon shift in the Linear Gauss Markov model: <code>python run_longterm.py</code>
- Simulation in different measures: <code>python run_measures.py</code>
- Simulation in the two-factor Hull-White model: <code>python run_hw2f.py</code>
- Wrong-Way-Risk: <code>python run_wwr.py</code>
- Flip View, switch perspectives easily for XVA: <code>python run_flipview.py</code>

### Swap cashflow cubes

Run the two cashflow examples from this directory. They reuse `portfolio_swap.xml`
(`Swap_20`, a EUR 10 million, 20-year fixed/6M Euribor swap), `simulation.xml` for
the model and simulated market, and the shared market, pricing and netting inputs.
`simulation_swap_cashflows.xml` supplies a monthly simulation and cashflow-bucket
grid covering the swap's maturity, with 256 simulation paths. The AMC example
uses the `CrossAssetModel`/`AMC` swap engine with 4096 training paths.

Results are written to `Output/swap_cashflows_mc` and `Output/swap_cashflows_amc`.
Both enable `simulation/storeFlowsCashflowCube` and write:

- `cashflowcube.csv.gz`: the serialized cashflow cube (cube serialization is
  enabled with `simulation/writeCube` and `simulation/writeCashflowCube`).
- `cashflowcube.csv`: a readable cube report (`xva/cashflowCubeOutputFile`).
- `flows.csv`: today's projected cashflow report, distinct from the path cashflow cube.
- `exposure_trade_Swap_20.csv`: the simulated exposure profile.

The NPV cube and aggregation scenario data are also serialized.

The cube contains realized, undiscounted amounts in payment currency, aggregated
by netting set (`CPTY_A`), cashflow date bucket, path, currency and sign. The date
in the cube report is a bucket boundary, not necessarily the actual payment date.
Fixed receipts repeat across paths; floating payments vary with simulated fixings.
MC and AMC use different valuation/fixing-state approximations, so their path
cashflows need not match exactly. These small sample counts illustrate cube
population rather than convergence.
The reused multi-asset model configuration can emit a calibration warning for
its unrelated WTI commodity component; both swap cashflow cubes are still populated.

## Calibrations:
- HW n-factor historical calibration : <code> python run_hwhistoricalcalibration.py</code>
