# Market Risk with Par Rates

The examples in this folder supplement those in the `MarketRisk` folder by demonstrating how to use par rates as direct inputs in the market risk context. Currently, only yield curve par rates may be shifted.

The `Input/SharedInputs` directory contains common inputs for the examples described below. When a particular example needs an input file different to those in the common inputs, it will be provided in the example directory next to the `ore.xml` and `run.py` file for that particular example.

In the common inputs there is a `simulation_non_par.xml` and a `simulation_par.xml`. The former is for examples that involve shifting yield curve zero rates i.e. the existing sensitivity type covered in the `MarketRisk` examples. The latter is for examples where all yield curve shifts involve shifting par rates. The only difference is that a `YieldCurves` node is not needed in the `simulation.xml` file when all the yield curve shifts are in terms of par rates. Note that a sensitivity analysis may involve shifting par rates for some yield curves and zero rates for other yield curves. In this case, because some yield curve shifts are in terms of zero rates, you still need the `YieldCurves` in the `simulation.xml` file.

## Par Rates in Sensitivity Analysis

The `Input/Sensi` directory contains various sensitivity analysis configurations that demonstrate the use of par rates. Each example is described in the sections below where the section name is the example directory name. The corresponding expected output for each of the examples is given in `ExpectedOutput/Sensi`. There are four broad categories of par curve shift configuration:

1. Shift each instrument quote from the main curve configuration file in a prescribed way. This is covered in the `PointwiseLinked` and `PointwiseUnlinked` examples.

2. Take the original curve, bootstrapped according to a configuration provided in the main curve configuration file. Call this curve configuration the *main curve configuration* and the resulting bootstrapped curve the *original bootstrapped curve*. Define a separate curve configuration, the *par curve configuration* say. This can be completely unrelated to the original curve configuration i.e. it can have any allowable segments and quotes. The *original bootstrapped curve* is used to imply the par quotes specified in the *par curve configuration*. These par quotes are then shifted according to the configuration provided in the sensitivity configuration file. This is covered in the `PointwiseRedefined` example. The `ParConverted` example uses the existing par conversion machinery to generate par sensitivities analagous to those generated in the `PointwiseRedefined` example for comparison. Note that the approach in 1. is a special case of the approach in 2. here where the *par curve configuration* is identical to the *main curve configuration*. 

3. Shift groups of par quotes from the *par curve configuration* in a prescribed way. For example, a parallel shift of all par quotes, a shift of all quotes between two tenors etc. Curves using this configuration are covered in the `Mixed` example.

4. Provide a single shift and a set of shift tenors similar to what is provided for the zero rate shifts. Note that the set of shift tenors are separate from the set of pillar tenors given by the *par curve configuration*. A bump of the single shift size at each shift tenor induces a bump on the surrounding par rates. The bump mechanism is the same as that applied for zero rates i.e. flat at the edges and linear between shift tenors. This provides a par sensitivity at each shift tenor. This approach is only suitable where the par rates are sufficiently similar that a single bump size and type applies to all of them. Curves using this configuration are covered in the `Mixed` example.

### Example: `NonPar`

The `NonPar` example is the standard example covered in the existing `MarketRisk` examples where there are no par rates configured. This is provided as a baseline or starting point for the remaining examples below.

### Example: `PointwiseLinked`

This example has the most obvious configuration for par rates. The `sensitivity.xml` file specifies shifts for the par rates configured in the main curve configuration file i.e. `Input/SharedInputs/curveconfig.xml`. The shifts in this example are pointwise in the sense that pillars are shifted one at a time in the sensitivity analysis. We look at some excerpts below to explain the configuration.

In some cases, the par rate shift is a single value and type e.g. 1bp and absolute. In this case, the par sensitivity configuration is straightforward. For example, the `AUD-AONIA` excerpt below configures a par shift of 1bp absolute for every instrument that appears in the `AUD-AONIA` curve configured in the `Input/SharedInputs/curveconfig.xml` file. We can do this here because the instruments configured for `AUD-AONIA` in the main curve configuration file are a set of overnight index swaps and a fixing rate. A 1bp absolute shift is sensible for all of these.

```xml
<IndexCurve index="AUD-AONIA">
  <ShiftType>Absolute</ShiftType>
  <ShiftSize>0.0001</ShiftSize>
  <ShiftScheme>Forward</ShiftScheme>
  <ParShift>
    <CurveId>AUD-AONIA</CurveId>
  </ParShift>
</IndexCurve>
```

The main difference between this node and that for zero shifts is the addition of the `ParShift` node and the omission of the `ShiftTenors` node. The `ParShift` node must always be given to indicate that we want par rate shifts for the curve in question. It must always have a `CurveId` node giving the name of the curve from the *main curve configuration* file that is being shifted. The `ShiftTenors` are not needed in this example because the par rates define the pillars of the curve and the shifts are on these pillars. We will see an example below where the `ShiftTenors` are given.

The expected output for this example under `ExpectedOutput/Sensi/PointwiseLinked` then has factors of the form `IndexCurve/AUD-AONIA/2/IR_SWAP/RATE/AUD/2D/1D/1M` with `IsPar` column set to `true`. The factor here is self-explanatory i.e. it indicates that the sensitivity in this row is due to the shift in the market rate `IR_SWAP/RATE/AUD/2D/1D/1M`.

For other curves, the user may want to specify different shift types or sizes for different blocks of par rates in the curve configuration. The excerpts below from the `PointwiseLinked` example show how this can be done.

The example below is the sensitivity configuration for the USD discount curve. Again, it has the `ParShift` node with `CurveId` giving the name of the curve from the *main curve configuration* file that is being shifted. In this case, one single shift for all instruments in the curve configuration does not make sense. So, we need to add a `Definitions` node containing `Definition` nodes for each block of par rates that we want to shift in a particular way. Any `Definitions` node must be enclosed in a `Grouping` node which in turn must be enclosed in a `Groupings` node. For a pointwise shift, there must be exactly one `Grouping` node as shown in the excerpt.

Within a `Definition` node, you provide the `ShiftType` and `ShiftSize` for the block. To specify the quotes to shift, you can specify either a list of quote names or a regular expression, using C++ `std::regex` syntax, specifying the quote names to match. In the excerpt below, the former approach is used for the SOFR fixing i.e. a single quote `MM/RATE/USD/SOFR/0D/1D` is provided in the list under `Quotes`. For the overnight index futures and overnight index swaps, a regex is provided in the `QuoteRegex` node. In summary, we have configured an absolute shift of 1bp on the SOFR fixing rate and the OIS rates and an absolute shift of -0.01 on the overnight index futures. Note that, in the absence of a convexity adjustment, a shift of -0.01 on the overnight index futures is equivalent to a 1bp shift on the implied compounded SOFR rate.

Also shown in the example below is the `LinkedCurves` node. In general, this is not needed. However, there are two cases where this is useful. In this example the `USD-SOFR` curve is both the `DiscountCurve` for `USD` and the `IndexCurve` for `USD-SOFR`. In general, we want this represented as a single curve in the sensitivity analysis. In other words, if we for example shift `MM/RATE/USD/SOFR/0D/1D`, we want it to impact both the USD discount curve and the USD-SOFR index projection curve. Listing the curve with `type` `IndexCurve` and `identifier` `USD-SOFR` as a `LinkedCurve` does this. Note that when the `IndexCurve` for `USD-SOFR` is supplied here, it must not be added in the `IndexCurves` section of the sensitivity configuration XML file. Also note that both the USD discount curve and USD-SOFR index curve sensitivities will be in the resulting sensitivity output file under `DiscountCurve/USD/...` and there will be no `IndexCurve/USD-SOFR/...` entries. If you wanted the sensitivities listed under `IndexCurve/USD-SOFR/...`, you can omit the `DiscountCurve` for `USD`, add the same configuration as below for the `IndexCurve` for `USD-SOFR` and make the `DiscountCurve` for `USD` a `LinkedCurve` there. The `PointwiseUnlinked` example below shows how they can be configured as separate curves if necessary.

```xml
<DiscountCurve ccy="USD">
  <ShiftScheme>Forward</ShiftScheme>
  <LinkedCurves>
    <LinkedCurve type="IndexCurve" identifier="USD-SOFR"/>
  </LinkedCurves>
  <ParShift>
    <CurveId>USD-SOFR</CurveId>
    <Groupings>
      <Grouping>
        <Definitions>
          <Definition>
            <ShiftType>Absolute</ShiftType>
            <ShiftSize>0.0001</ShiftSize>
            <Quotes>
              <Quote>MM/RATE/USD/SOFR/0D/1D</Quote>
            </Quotes>
          </Definition>
          <Definition>
            <ShiftType>Absolute</ShiftType>
            <ShiftSize>-0.01</ShiftSize>
            <QuoteRegex>OI_FUTURE/PRICE/USD/[0-9]{4}-[0-9]{2}/XCME:SRA/3M</QuoteRegex>
          </Definition>
          <Definition>
            <ShiftType>Absolute</ShiftType>
            <ShiftSize>0.0001</ShiftSize>
            <QuoteRegex>IR_SWAP/RATE/USD/SOFR/0D/1D/.+</QuoteRegex>
          </Definition>
        </Definitions>
      </Grouping>
    </Groupings>
  </ParShift>
</DiscountCurve>
```

The second case where the `LinkedCurves` node is useful is for Ibor fallback projection curves. The example portfolio has trades referencing `EUR-EONIA` and `GBP-LIBOR-3M` which are discontinued indices. They have Ibor fallback curves configured in the curve configuration file that reference the associated RFR indices `EUR-ESTER` and `GBP-SONIA` respectively. When we bump `EUR-ESTER` and `GBP-SONIA`, we want this to impact the fallback indices for `EUR-EONIA` and `GBP-LIBOR-3M`. To do this, we need to list the fallback curve name for the discontinued index as a `LinkedCurve` in the configuration for the associated RFR index. The configuration for the two examples here are given in the excerpts below. Note that there will be no entries for `IndexCurve/EUR-EONIA/...` or `IndexCurve/GBP-LIBOR-3M/...` in the sensitivity output as the impacts will be included under `IndexCurve/EUR-ESTER/...` or `IndexCurve/GBP-SONIA/...` respectively.

```xml
<IndexCurve index="EUR-ESTER">
  <ShiftType>Absolute</ShiftType>
  <ShiftSize>0.0001</ShiftSize>
  <ShiftScheme>Forward</ShiftScheme>
  <LinkedCurves>
    <LinkedCurve type="IndexCurve" identifier="EUR-EONIA"/>
  </LinkedCurves>
  <ParShift>
    <CurveId>EUR-ESTER</CurveId>
  </ParShift>
</IndexCurve>
```

```xml
<IndexCurve index="GBP-SONIA">
  <ShiftType>Absolute</ShiftType>
  <ShiftSize>0.0001</ShiftSize>
  <ShiftScheme>Forward</ShiftScheme>
  <LinkedCurves>
    <LinkedCurve type="IndexCurve" identifier="GBP-LIBOR-3M"/>
  </LinkedCurves>
  <ParShift>
    <CurveId>GBP-SONIA</CurveId>
  </ParShift>
</IndexCurve>
```

The final excerpt below is simply another example of the type of configuration that was discussed in the `USD-SOFR` case above. It is the configuration for the AUD discount curve. Note that the FX forward market inputs are in points and the shift should be in the same units as the market input. In particular, the configuration below is for an absolute shift of 1bp in the forward points. Note that the `name` attribute on the `Definition` node is an optional free field and is used in warning or error messages to help diagnose issues with a configuration. 

```xml
<DiscountCurve ccy="AUD">
  <ShiftScheme>Forward</ShiftScheme>
  <ParShift>
    <CurveId>AUD-IN-USD</CurveId>
    <Groupings>
      <Grouping>
        <Definitions>
          <Definition name="fxf">
            <ShiftType>Absolute</ShiftType>
            <!-- This is in the units of the input market quote from market data file -->
            <!-- Points factor for USD AUD forwards in 10,000 -->
            <ShiftSize>1</ShiftSize>
            <QuoteRegex>FXFWD/RATE/AUD/USD/.+</QuoteRegex>
          </Definition>
          <Definition name="xccy_basis">
            <ShiftType>Absolute</ShiftType>
            <ShiftSize>0.0001</ShiftSize>
            <QuoteRegex>CC_BASIS_SWAP/BASIS_SPREAD/USD/1D/AUD/3M/.+</QuoteRegex>
          </Definition>
        </Definitions>
      </Grouping>
    </Groupings>
  </ParShift>
</DiscountCurve>
```

The `PointwiseLinkedSensiTemplate` example is the same as `PointwiseLinked` except that it tests the use of the sensitivity template key for par rates. This is currently only a functional test where for template `IR_Analytical`, the shift sizes are increased by a factor of 10. We can then see the change filtering through to the results in `sensitivity_scenario.csv`.

The `PointwiseLinkedMultiThreaded` example is the same as `PointwiseLinked` except that `nThreads` is set to `2` in `ore.xml` to test that the multi-threaded valuation engine works with par rates and produces the same results as the single-threaded valuation engine.

### Example: `PointwiseUnlinked`

The `PointwiseUnlinked` example is identical to the `PointwiseLinked` example except that the `IndexCurve` for `USD-SOFR` is configured as a separate curve in the `IndexCurves` section of the sensitivity XML configuration and is not given as a `LinkedCurve` in the `USD` `DiscountCurve` node. This means that the USD-SOFR index curve is treated as a separate curve from the USD discount curve in the sensitivity analysis and in particular the `Quote` objects in ORE that feed into the bootstrap procedure for the two curves are separate. In the sensitivity output under `ExpectedOutput/Sensi/PointwiseUnlinked`, there are therefore entries for both `DiscountCurve/USD/...` and `IndexCurve/USD-SOFR/...`.

Note that in this example the two curves are configured in the same way. In other words, it is a pointwise shift of the pillars defined in the main curve *main curve configuration* file for the curve `USD-SOFR` for both curves. The approach outlined below in the `PointwiseRedefined` example can be used to redefine the pillars in different ways for the two curves also.

### Example: `PointwiseRedefined`

The `ParConverted` example gives an ISDA SIMM CRIF style sensitivity configuration for our example portfolio. In particular, it uses the existing par conversion machinery to transform zero sensitivities to par rate sensitivities. The tenor points and instrument types at those tenor points are configured in the sensitivity XML configuration file using the `ParConversion` node.

The `PointwiseRedefined` example attempts to generate analagous sensitivities by bumping par rates directly. The first thing to notice is that a new parameter `parCurveConfigFile` is provided in the `sensitivity` `Analytic` section of the ORE XML configuration file. This parameter gives the path to the *par curve configuration* file discussed in the section [Par Rates in Sensitivity Analysis](#par-rates-in-sensitivity-analysis) above. This *par curve configuration* file redefines the base curve to be bumped using the existing *original bootstrapped curve* from the *main curve configuration* file. The *par curve configuration* file works as an override. If a curve configuration for a given curve is not provided in this file, the curve configuration is taken from the *main curve configuration* file.

We look at a single curve here to explain the process in detail. The excerpt below shows the `USD-SOFR` curve configuration from the *main curve configuration* file with some details omitted. The market data input file provides the quotes given in this configuration and a yield curve is bootstrapped using this configuration as usual. We call this the *original bootstrapped curve*.

```xml
<YieldCurve>
  <CurveId>USD-SOFR</CurveId>
  <!-- Omitted details -->
  <Segments>
    <Simple>
      <Type>Deposit</Type>
      <Quotes>
        <Quote>MM/RATE/USD/SOFR/0D/1D</Quote>
      </Quotes>
      <Conventions>USD-ON-SOFR-DEPOSIT</Conventions>
      <!-- Omitted details -->
    </Simple>
    <Simple>
      <Type>Future</Type>
      <Quotes>
        <Quote>OI_FUTURE/PRICE/USD/2026-05/XCME:SRA/3M</Quote>
        <Quote>OI_FUTURE/PRICE/USD/2026-06/XCME:SRA/3M</Quote>
        <!-- More OI future quotes -->
      </Quotes>
      <Conventions>USD-SOFR-3M-FUTURES</Conventions>
      <!-- Omitted details -->
    </Simple>
    <Simple>
      <Type>OIS</Type>
      <Quotes>
        <Quote optional="true">IR_SWAP/RATE/USD/SOFR/0D/1D/2Y</Quote>
        <Quote optional="true">IR_SWAP/RATE/USD/SOFR/0D/1D/3Y</Quote>
        <!-- More OIS quotes -->
      </Quotes>
      <Conventions>USD-SOFR-OIS</Conventions>
      <!-- Omitted details -->
    </Simple>
  </Segments>
  <!-- Omitted details -->
</YieldCurve>
```

The *par curve configuration* file then gives the *par curve configuration* below for `USD-SOFR`. This gives a different set of instruments and pillars for the `USD-SOFR` curve. At the start of the sensitivity analysis, the *original bootstrapped curve* is used to imply values for each of the quotes in the *par curve configuration*. Note that these implied par rates can be viewed in the `sensitivity_config.csv` file in the expected output. A new yield curve, the *par implied curve*, is built using these implied quotes according to the *par curve configuration*. In this case, the redefined *par implied curve* uses the ISDA SIMM CRIF style configuration as mentioned above.

```xml
<YieldCurve>
  <CurveId>USD-SOFR</CurveId>
  <!-- Omitted details -->
  <Segments>
    <Simple>
      <Type>Deposit</Type>
      <Quotes>
        <Quote>MM/RATE/USD/SOFR/0D/2W</Quote>
        <Quote>MM/RATE/USD/SOFR/0D/1M</Quote>
        <Quote>MM/RATE/USD/SOFR/0D/3M</Quote>
        <Quote>MM/RATE/USD/SOFR/0D/6M</Quote>
      </Quotes>
      <Conventions>USD-ON-DEPOSIT</Conventions>
      <!-- Omitted details -->
    </Simple>
    <Simple>
      <Type>OIS</Type>
      <Quotes>
        <Quote>IR_SWAP/RATE/USD/SOFR/2D/1D/1Y</Quote>
        <Quote>IR_SWAP/RATE/USD/SOFR/2D/1D/2Y</Quote>
        <Quote>IR_SWAP/RATE/USD/SOFR/2D/1D/3Y</Quote>
        <Quote>IR_SWAP/RATE/USD/SOFR/2D/1D/5Y</Quote>
        <Quote>IR_SWAP/RATE/USD/SOFR/2D/1D/10Y</Quote>
        <Quote>IR_SWAP/RATE/USD/SOFR/2D/1D/15Y</Quote>
        <Quote>IR_SWAP/RATE/USD/SOFR/2D/1D/20Y</Quote>
        <Quote>IR_SWAP/RATE/USD/SOFR/2D/1D/30Y</Quote>
      </Quotes>
      <Conventions>USD-OIS</Conventions>
      <!-- Omitted details -->
    </Simple>
  </Segments>
  <!-- Omitted details -->
</YieldCurve>
```

These implied par quotes are then shifted during the sensitivity analysis according to the configuration provided in the sensitivity XML configuration file. For example, the sensitivity configuration for the *par implied curve* for `USD-SOFR` is given in the following excerpt. Note that because the redefined curve has deposit rates and OIS rates, the sensitivity configuration is more straightforward than it was for the original USD-SOFR curve in the `PointwiseLinked` and `PointwiseUnlinked` examples above.

```xml
<DiscountCurve ccy="USD">
  <ShiftType>Absolute</ShiftType>
  <ShiftSize>0.0001</ShiftSize>
  <ShiftScheme>Forward</ShiftScheme>
  <LinkedCurves>
    <LinkedCurve type="IndexCurve" identifier="USD-SOFR"/>
  </LinkedCurves>
  <ParShift>
    <CurveId>USD-SOFR</CurveId>
  </ParShift>
</DiscountCurve>ountCurve>
```

As mentioned before, if the *par curve configuration* is set up identical to the *main curve configuration* (which is the case if it is omitted from the *par curve configuration* file), the implied par rates should equal the input quotes from the market data file and the *par implied curve* should be identical to the *original bootstrapped curve*.

The `USD-SOFR` curve above was a straightforward redefinition since it involved only a single curve. We look now at a curve that has multiple curves in its definition. The process is the same but it is worth explaining in detail. The excerpt below shows the *main curve configuration* for `AUD-IN-USD`. As shown below, this AUD discount curve depends on the `AUD-BBSW-3M` and `USD-SOFR` curves.

```xml
<YieldCurve>
  <CurveId>AUD-IN-USD</CurveId>
  <Currency>AUD</Currency>
  <!-- Omitted details -->
  <Segments>
    <CrossCurrency>
      <Type>FX Forward</Type>
      <Quotes>
        <Quote optional="true">FXFWD/RATE/AUD/USD/ON</Quote>
        <Quote optional="true">FXFWD/RATE/AUD/USD/TN</Quote>
        <!-- More FX forward quotes -->
      </Quotes>
      <Conventions>AUD-USD-FX</Conventions>
      <!-- Omitted details -->
      <SpotRate>FX/RATE/AUD/USD</SpotRate>
    </CrossCurrency>
    <CrossCurrency>
      <Type>Cross Currency Basis Swap</Type>
      <Quotes>
        <Quote optional="true">CC_BASIS_SWAP/BASIS_SPREAD/USD/1D/AUD/3M/1Y</Quote>
        <Quote optional="true">CC_BASIS_SWAP/BASIS_SPREAD/USD/1D/AUD/3M/2Y</Quote>
        <!-- More cross currency basis swap quotes -->
      </Quotes>
      <Conventions>USD-AUD-ON-XCCY-BASIS</Conventions>
      <!-- Omitted details -->
      <SpotRate>FX/RATE/AUD/USD</SpotRate>
      <ProjectionCurveDomestic>AUD-BBSW-3M</ProjectionCurveDomestic>
      <ProjectionCurveForeign>USD-SOFR</ProjectionCurveForeign>
    </CrossCurrency>
  </Segments>
  <!-- Omitted details -->
</YieldCurve>
```

The *par curve configuration* for the redefined AUD discount curve is given below. Again, the *original bootstrapped curve* is used to generate the implied par quotes shown and the *par implied curve* for AUD discount is built using the quotes.

```xml
<YieldCurve>
  <CurveId>AUD-IN-USD</CurveId>
  <Currency>AUD</Currency>
  <!-- Omitted details -->
  <Segments>
    <Simple>
      <Type>Deposit</Type>
      <Quotes>
        <Quote>MM/RATE/AUD/0D/2W</Quote>
        <Quote>MM/RATE/AUD/0D/1M</Quote>
        <Quote>MM/RATE/AUD/0D/3M</Quote>
        <Quote>MM/RATE/AUD/0D/6M</Quote>
      </Quotes>
      <Conventions>AUD-ON-DEPOSIT</Conventions>
      <!-- Omitted details -->
    </Simple>
    <Simple>
      <Type>OIS</Type>
      <Quotes>
        <Quote>IR_SWAP/RATE/AUD/2D/1D/1Y</Quote>
        <Quote>IR_SWAP/RATE/AUD/2D/1D/2Y</Quote>
        <Quote>IR_SWAP/RATE/AUD/2D/1D/3Y</Quote>
        <Quote>IR_SWAP/RATE/AUD/2D/1D/5Y</Quote>
        <Quote>IR_SWAP/RATE/AUD/2D/1D/10Y</Quote>
        <Quote>IR_SWAP/RATE/AUD/2D/1D/15Y</Quote>
        <Quote>IR_SWAP/RATE/AUD/2D/1D/20Y</Quote>
        <Quote>IR_SWAP/RATE/AUD/2D/1D/30Y</Quote>
      </Quotes>
      <Conventions>AUD-OIS</Conventions>
      <!-- Omitted details -->
    </Simple>
  </Segments>
  <!-- Omitted details -->
</YieldCurve>
```

In the sensitivity XML configuration there are also yield curves set up for discounting cross currency basis swaps in a given currency `CCY`. They must have the name `__XCCY__-CCY`. The configuration for `__XCCY__-AUD` is shown below.

```xml
<YieldCurve name="__XCCY__-AUD">
  <ShiftType>Absolute</ShiftType>
  <ShiftSize>0.0001</ShiftSize>
  <ShiftScheme>Forward</ShiftScheme>
  <ParShift>
    <CurveId>AUD-IN-USD</CurveId>
    <ParCurveId>AUD-IN-USD-XCCY</ParCurveId>
  </ParShift>
</YieldCurve>
```

Note here that `ParCurveId` is used to point at the curve configuration `AUD-IN-USD-XCCY` in the *par curve configuration* file which is given in the excerpt below. The *original bootstrapped curve* objects for `AUD-BBSW-3M`, `USD-SOFR` and `AUD-IN-USD` are used to generate the implied par cross currency basis swap spread quotes.

```xml
<YieldCurve>
  <CurveId>AUD-IN-USD-XCCY</CurveId>
  <Currency>AUD</Currency>
  <!-- Omitted details -->
  <Segments>
    <CrossCurrency>
      <Type>Cross Currency Basis Swap</Type>
      <Quotes>
        <Quote>CC_BASIS_SWAP/BASIS_SPREAD/USD/1D/AUD/3M/2W</Quote>
        <Quote>CC_BASIS_SWAP/BASIS_SPREAD/USD/1D/AUD/3M/1M</Quote>
        <!-- More cross currency basis swaps -->
      </Quotes>
      <Conventions>USD-AUD-XCCY-BASIS</Conventions>
      <!-- Omitted details -->
      <SpotRate>FX/RATE/AUD/USD</SpotRate>
      <ProjectionCurveDomestic>AUD-BBSW-3M</ProjectionCurveDomestic>
      <ProjectionCurveForeign>USD-SOFR</ProjectionCurveForeign>
    </CrossCurrency>
  </Segments>
  <!-- Omitted details -->
  <Report/>
</YieldCurve>
```

So, an *original bootstrapped curve*, here `AUD-IN-USD` provided in the `CurveId` node, can be redefined to multiple *par implied curve* objects for sensitivity analysis. In this case, it is redefined for `DiscountCurve` `AUD` via the `AUD-IN-USD` curve in the *par curve configuration* file and `YieldCurve` `__XCCY__-AUD` via the `AUD-IN-USD-XCCY` curve in the *par curve configuration* file. In general, an *original bootstrapped curve* is simply redefined to a single *par implied curve* and there is no need for the `ParCurveId` node because the `CurveId` gives both the curve configuration in the *main curve configuration* file and the *par curve configuration* file. However, this case is an example where we want two *par implied curve* objects in the sensitivity analysis from a single *original bootstrapped curve* object.

Another thing to note from this `PointwiseRedefined` example is that if multiple *par curve configuration* instances share quotes for the same instrument, the quotes should be given different names. Otherwise, a bump in the quote will impact both curves. For example, we have the following *par curve configuration* for `AUD-AONIA`. Compare it to the *par curve configuration* given for `AUD-IN-USD` above. If we did not use `MM/RATE/AUD/AONIA/0D/<tenor>` in `AUD-AONIA` here and instead used `MM/RATE/AUD/0D/<tenor>`, the same implied par rates would be generated and the same yield curve would be built for `AUD-AONIA`. However, these quotes overlap with those provided for `AUD-IN-USD` and a shift of `MM/RATE/AUD/0D/<tenor>` would impact both curves and lead to incorrect or at least misleading sensitivities in the output. To avoid this, you can use the index field in the quote string to differentiate the quotes. A similar approach is used for the swap quotes here. If you inadvertently add overlapping quotes, you will see a warning in the log file of the form `Skipped MarketDatum <market data name> - this is already present`. In general, each redefined par curve will contain a unique set of quotes much like the main curve configurations. This issue is more a consequence of ISDA SIMM CRIF using "synthetic" instruments for the sensitivity pillars.

```xml
<YieldCurve>
  <CurveId>AUD-AONIA</CurveId>
  <Currency>AUD</Currency>
  <!-- Omitted details -->
  <Segments>
    <Simple>
      <Type>Deposit</Type>
      <Quotes>
        <Quote>MM/RATE/AUD/AONIA/0D/2W</Quote>
        <Quote>MM/RATE/AUD/AONIA/0D/1M</Quote>
        <Quote>MM/RATE/AUD/AONIA/0D/3M</Quote>
        <Quote>MM/RATE/AUD/AONIA/0D/6M</Quote>
      </Quotes>
      <Conventions>AUD-ON-DEPOSIT</Conventions>
      <!-- Omitted details -->
    </Simple>
    <Simple>
      <Type>OIS</Type>
      <Quotes>
        <Quote>IR_SWAP/RATE/AUD/AONIA/2D/1D/1Y</Quote>
        <Quote>IR_SWAP/RATE/AUD/AONIA/2D/1D/2Y</Quote>
        <!-- More OIS quotes -->
      </Quotes>
      <Conventions>AUD-OIS</Conventions>
      <!-- Omitted details -->
    </Simple>
  </Segments>
  <!-- Omitted details -->
</YieldCurve>
```

One final thing to note regarding redefined par curves relates to the `AverageOIS` yield curve segment. Each quote in that segment contains a spread quote and a swap rate quote. For example, you have `CompositeQuote` nodes of the form given below. The par rate that is implied is the spread quote value. This means that the swap quote value must be available. If the swap quote value is present in the original market data, it is used and there is no issue. However, the swap quote value may not be present in the original market data, due to the redefined par configuration having new tenors. If this is the case, the swap quote must appear in another configuration in the *par curve configuration* file. In particular, if this is the case, the par swap quote will have been implied and will then be available to allow the average OIS spread to be implied. Care is taken to leave yield curves with average OIS segments until last when implying par rates for exactly this reason.

```xml
<AverageOIS>
  <Type>Average OIS</Type>
  <Quotes>
    <CompositeQuote>
      <SpreadQuote>BASIS_SWAP/BASIS_SPREAD/1D/3M/GBP/BASE_LIBOR/1Y</SpreadQuote>
      <RateQuote>IR_SWAP/RATE/GBP/0D/3M/1Y</RateQuote>
    </CompositeQuote>
    <CompositeQuote>
      <SpreadQuote>BASIS_SWAP/BASIS_SPREAD/1D/3M/GBP/BASE_LIBOR/2Y</SpreadQuote>
      <RateQuote>IR_SWAP/RATE/GBP/0D/3M/2Y</RateQuote>
    </CompositeQuote>
  </Quotes>
</AverageOIS>
```

### Example: `Mixed`

The `Mixed` example demonstrates a couple of additional features available when shifting par rates. Note that the examples do not use a separate `parCurveConfigFile` as in the `PointwiseRedefined` example above but the features described here work equally well on a redefined par curve.

#### Groupings

The par rate shifts in the examples above were pointwise in that each par rate was shifted and then reset to its original value before the next par rate was shifted. The par rate quotes in a given curve configuration can be partitioned into groups and all quotes in a group can be shifted together. The group can be given a name and this name is provided in the sensitivity output file to identify the resulting sensitivity. To allow for this, the `Grouping` nodes can be used.

We provide a concrete configuration from the `Mixed` example to demonstrate the usage. The excerpt below is from the `AUD-IN-USD` sensitivity configuration. Recall for the pointwise shifts that there must be exactly one `Grouping` and the `Grouping` must not have a `name` attribute. Providing a `name` attribute to the `Grouping` indicates that you want the par rate quotes in the `Grouping` shifted together according to the `Definition` nodes provided in the `Grouping`. The configuration below configures two shifts:

1. shift all FX forward points together by 1bp and label the sensitivity in the output file with `fx_forwards`

2. shift all cross currency basis swap spreads together by 1bp and label the sensitivity in the output file with `cross_currency_basis`

In the resulting sensitivity output file, the associated sensitivities have `DiscountCurve/AUD/1/fx_forwards` and `DiscountCurve/AUD/0/cross_ccy_basis` in the `Factor_1` column.

```xml
<DiscountCurve ccy="AUD">
  <ShiftScheme>Forward</ShiftScheme>
  <ParShift>
    <CurveId>AUD-IN-USD</CurveId>
    <Groupings>
      <Grouping name="fx_forwards">
        <Definitions>
          <Definition name="fxf">
            <ShiftType>Absolute</ShiftType>
            <ShiftSize>1</ShiftSize>
            <QuoteRegex>FXFWD/RATE/AUD/USD/.+</QuoteRegex>
          </Definition>
        </Definitions>
      </Grouping>
      <Grouping name="cross_ccy_basis">
        <Definitions>
          <Definition name="xccy_basis">
            <ShiftType>Absolute</ShiftType>
            <ShiftSize>0.0001</ShiftSize>
            <QuoteRegex>CC_BASIS_SWAP/BASIS_SPREAD/USD/1D/AUD/3M/.+</QuoteRegex>
          </Definition>
        </Definitions>
      </Grouping>
    </Groupings>
  </ParShift>
</DiscountCurve>
```

Another example is partitioning the quotes into tenor groups as shown below in the GBP discount curve configuration. The resulting sensitivity output will have `DiscountCurve/GBP/3/6M`, `DiscountCurve/GBP/1/1Y`, `DiscountCurve/GBP/2/5Y`, `DiscountCurve/GBP/0/10Y` and `DiscountCurve/GBP/4/>10Y`.

```xml
<DiscountCurve ccy="GBP">
  <ShiftScheme>Forward</ShiftScheme>
  <ParShift>
    <CurveId>GBP-IN-USD</CurveId>
    <Groupings>
      <Grouping name="6M">
        <Definitions>
          <Definition name="to_6M">
            <ShiftType>Absolute</ShiftType>
            <ShiftSize>1</ShiftSize>
            <Quotes>
              <Quote>FXFWD/RATE/GBP/USD/ON</Quote>
              <Quote>FXFWD/RATE/GBP/USD/TN</Quote>
              <Quote>FXFWD/RATE/GBP/USD/SN</Quote>
              <!-- More quotes between SN and 6M -->
              <Quote>FXFWD/RATE/GBP/USD/6M</Quote>
            </Quotes>
          </Definition>
        </Definitions>
      </Grouping>
      <Grouping name="1Y">
        <Definitions>
          <Definition name="6M_to_1Y">
            <ShiftType>Absolute</ShiftType>
            <ShiftSize>1</ShiftSize>
            <Quotes>
              <Quote>FXFWD/RATE/GBP/USD/8M</Quote>
              <!-- More quotes between 8M and 1Y -->
              <Quote>FXFWD/RATE/GBP/USD/1Y</Quote>
            </Quotes>
          </Definition>
        </Definitions>
      </Grouping>
      <Grouping name="5Y">
        <Definitions>
          <Definition name="fxf_1Y_to_5Y">
            <ShiftType>Absolute</ShiftType>
            <ShiftSize>1</ShiftSize>
            <Quotes>
              <Quote>FXFWD/RATE/GBP/USD/15M</Quote>
              <Quote>FXFWD/RATE/GBP/USD/18M</Quote>
              <Quote>FXFWD/RATE/GBP/USD/21M</Quote>
            </Quotes>
          </Definition>
          <Definition name="xccy_basis_1Y_to_5Y">
            <ShiftType>Absolute</ShiftType>
            <ShiftSize>0.0001</ShiftSize>
            <Quotes>
              <Quote>CC_BASIS_SWAP/BASIS_SPREAD/USD/1D/GBP/1D/2Y</Quote>
              <!-- More cross currency basis quotes between 2Y and 5Y -->
              <Quote>CC_BASIS_SWAP/BASIS_SPREAD/USD/1D/GBP/1D/5Y</Quote>
            </Quotes>
          </Definition>
        </Definitions>
      </Grouping>
      <Grouping name="10Y">
        <Definitions>
          <Definition name="xccy_basis_5Y_to_10Y">
            <ShiftType>Absolute</ShiftType>
            <ShiftSize>0.0001</ShiftSize>
            <Quotes>
              <Quote>CC_BASIS_SWAP/BASIS_SPREAD/USD/1D/GBP/1D/6Y</Quote>
              <!-- More cross currency basis quotes between 6Y and 10Y -->
              <Quote>CC_BASIS_SWAP/BASIS_SPREAD/USD/1D/GBP/1D/10Y</Quote>
            </Quotes>
          </Definition>
        </Definitions>
      </Grouping>
      <Grouping name=">10Y">
        <Definitions>
          <Definition name="xccy_basis_gt_10Y">
            <ShiftType>Absolute</ShiftType>
            <ShiftSize>0.0001</ShiftSize>
            <Quotes>
              <Quote>CC_BASIS_SWAP/BASIS_SPREAD/USD/1D/GBP/1D/12Y</Quote>
              <!-- More cross currency basis quotes between 12Y and 50Y -->
              <Quote>CC_BASIS_SWAP/BASIS_SPREAD/USD/1D/GBP/1D/50Y</Quote>
            </Quotes>
          </Definition>
        </Definitions>
      </Grouping>
    </Groupings>
  </ParShift>
</DiscountCurve>
```

#### Gridded

Another feature shown in the `Mixed` example is the use of an exogenous tenor structure similar to that used for zero rates. We use the concrete example below for `AUD-AONIA` to demonstrate the configuration. The `ShiftTenors` node is provided to indicate that we want this gridded approach. The *par implied curve* is generated for `AUD-AONIA` as explained above in previous examples. It has its own set of pillar dates and corresponding pillar times along with par rate quotes at these times. The single shift in the `ShiftSize` node is applied at each tenor in the `ShiftTenors` node to give a sensitivity for each such tenor. The application of the shift for a given shift tenor induces a shift on the surrounding par rates. The bump mechanism is the same as that applied for zero rates i.e. flat at the edges and linear between shift tenors. We provide tables below to explain the shift mechanism in more detail.

```xml
<IndexCurve index="AUD-AONIA">
  <ShiftType>Absolute</ShiftType>
  <ShiftSize>0.0001</ShiftSize>
  <ShiftScheme>Forward</ShiftScheme>
  <ShiftTenors>2W, 1M, 3M, 6M, 1Y, 2Y, 3Y, 5Y, 10Y, 15Y, 20Y, 30Y</ShiftTenors>
  <ParShift>
    <CurveId>AUD-AONIA</CurveId>
  </ParShift>
</IndexCurve>
```

The valuation date in the example is 17 Aug 2026. The shift tenors and corresponding times are given in the following table. The times are generated using `A365F` day count between valuation date and valuation date plus shift tenor.

| **tenor** | 2W      | 1M      | 3M      | 6M      | 1Y      | 2Y      | 3Y      | 5Y      | 10Y      | 15Y      | 20Y      | 30Y      |
| --------- | ------- | ------- | ------- | ------- | ------- | ------- | ------- | ------- | -------- | -------- | -------- | -------- |
| **time**  | 0.03836 | 0.08493 | 0.25205 | 0.50411 | 1.00000 | 2.00274 | 3.00274 | 5.00274 | 10.00822 | 15.01096 | 20.01370 | 30.02192 |

The shifts are then applied on the par rates to generate a shifted set of par rates for each tenor. The `base` column below gives the par rates for the `AUD-AONIA` curve and `times` gives the pillar times. The columns `2W`, `1M`, ..., `30Y` give the shifted par rates for that tenor resulting from applying a 1bp shift at the corresponding shift time.

| times   | base     | 2W       | 1M       | 3M       | 6M       | 1Y       | 2Y       | 3Y       | 5Y       | 10Y      | 15Y      | 20Y      | 30Y      |
| ------- | -------- | -------- | -------- | -------- | -------- | -------- | -------- | -------- | -------- | -------- | -------- | -------- | -------- |
| 0.0027  | 0.043500 | 0.043600 | 0.043500 | 0.043500 | 0.043500 | 0.043500 | 0.043500 | 0.043500 | 0.043500 | 0.043500 | 0.043500 | 0.043500 | 0.043500 |
| 0.0301  | 0.043530 | 0.043630 | 0.043530 | 0.043530 | 0.043530 | 0.043530 | 0.043530 | 0.043530 | 0.043530 | 0.043530 | 0.043530 | 0.043530 | 0.043530 |
| 0.1014  | 0.043590 | 0.043590 | 0.043680 | 0.043600 | 0.043590 | 0.043590 | 0.043590 | 0.043590 | 0.043590 | 0.043590 | 0.043590 | 0.043590 | 0.043590 |
| 0.1781  | 0.043780 | 0.043780 | 0.043824 | 0.043836 | 0.043780 | 0.043780 | 0.043780 | 0.043780 | 0.043780 | 0.043780 | 0.043780 | 0.043780 | 0.043780 |
| 0.2685  | 0.044070 | 0.044070 | 0.044070 | 0.044163 | 0.044077 | 0.044070 | 0.044070 | 0.044070 | 0.044070 | 0.044070 | 0.044070 | 0.044070 | 0.044070 |
| 0.3507  | 0.044390 | 0.044390 | 0.044390 | 0.044451 | 0.044429 | 0.044390 | 0.044390 | 0.044390 | 0.044390 | 0.044390 | 0.044390 | 0.044390 | 0.044390 |
| 0.4301  | 0.044670 | 0.044670 | 0.044670 | 0.044699 | 0.044741 | 0.044670 | 0.044670 | 0.044670 | 0.044670 | 0.044670 | 0.044670 | 0.044670 | 0.044670 |
| 0.5205  | 0.044900 | 0.044900 | 0.044900 | 0.044900 | 0.044997 | 0.044903 | 0.044900 | 0.044900 | 0.044900 | 0.044900 | 0.044900 | 0.044900 | 0.044900 |
| 0.7589  | 0.045460 | 0.045460 | 0.045460 | 0.045460 | 0.045509 | 0.045511 | 0.045460 | 0.045460 | 0.045460 | 0.045460 | 0.045460 | 0.045460 | 0.045460 |
| 1.0164  | 0.045800 | 0.045800 | 0.045800 | 0.045800 | 0.045800 | 0.045898 | 0.045802 | 0.045800 | 0.045800 | 0.045800 | 0.045800 | 0.045800 | 0.045800 |
| 1.5205  | 0.045510 | 0.045510 | 0.045510 | 0.045510 | 0.045510 | 0.045558 | 0.045562 | 0.045510 | 0.045510 | 0.045510 | 0.045510 | 0.045510 | 0.045510 |
| 2.0192  | 0.045480 | 0.045480 | 0.045480 | 0.045480 | 0.045480 | 0.045480 | 0.045578 | 0.045482 | 0.045480 | 0.045480 | 0.045480 | 0.045480 | 0.045480 |
| 3.0164  | 0.045260 | 0.045260 | 0.045260 | 0.045260 | 0.045260 | 0.045260 | 0.045260 | 0.045359 | 0.045261 | 0.045260 | 0.045260 | 0.045260 | 0.045260 |
| 4.0137  | 0.045410 | 0.045410 | 0.045410 | 0.045410 | 0.045410 | 0.045410 | 0.045410 | 0.045459 | 0.045461 | 0.045410 | 0.045410 | 0.045410 | 0.045410 |
| 5.0137  | 0.045790 | 0.045790 | 0.045790 | 0.045790 | 0.045790 | 0.045790 | 0.045790 | 0.045790 | 0.045890 | 0.045790 | 0.045790 | 0.045790 | 0.045790 |
| 6.0219  | 0.046340 | 0.046340 | 0.046340 | 0.046340 | 0.046340 | 0.046340 | 0.046340 | 0.046340 | 0.046420 | 0.046360 | 0.046340 | 0.046340 | 0.046340 |
| 7.0219  | 0.046940 | 0.046940 | 0.046940 | 0.046940 | 0.046940 | 0.046940 | 0.046940 | 0.046940 | 0.047000 | 0.046980 | 0.046940 | 0.046940 | 0.046940 |
| 8.0219  | 0.047580 | 0.047580 | 0.047580 | 0.047580 | 0.047580 | 0.047580 | 0.047580 | 0.047580 | 0.047620 | 0.047640 | 0.047580 | 0.047580 | 0.047580 |
| 9.0192  | 0.048180 | 0.048180 | 0.048180 | 0.048180 | 0.048180 | 0.048180 | 0.048180 | 0.048180 | 0.048200 | 0.048260 | 0.048180 | 0.048180 | 0.048180 |
| 10.0192 | 0.048700 | 0.048700 | 0.048700 | 0.048700 | 0.048700 | 0.048700 | 0.048700 | 0.048700 | 0.048700 | 0.048800 | 0.048700 | 0.048700 | 0.048700 |
| 12.0247 | 0.049550 | 0.049550 | 0.049550 | 0.049550 | 0.049550 | 0.049550 | 0.049550 | 0.049550 | 0.049550 | 0.049610 | 0.049590 | 0.049550 | 0.049550 |
| 15.0219 | 0.050440 | 0.050440 | 0.050440 | 0.050440 | 0.050440 | 0.050440 | 0.050440 | 0.050440 | 0.050440 | 0.050440 | 0.050540 | 0.050440 | 0.050440 |
| 20.0274 | 0.050850 | 0.050850 | 0.050850 | 0.050850 | 0.050850 | 0.050850 | 0.050850 | 0.050850 | 0.050850 | 0.050850 | 0.050850 | 0.050950 | 0.050850 |
| 25.0329 | 0.050540 | 0.050540 | 0.050540 | 0.050540 | 0.050540 | 0.050540 | 0.050540 | 0.050540 | 0.050540 | 0.050540 | 0.050540 | 0.050590 | 0.050590 |
| 30.0384 | 0.049960 | 0.049960 | 0.049960 | 0.049960 | 0.049960 | 0.049960 | 0.049960 | 0.049960 | 0.049960 | 0.049960 | 0.049960 | 0.049960 | 0.050060 |

## Par Rates in Stress Analysis

The `Input/Stress` directory contains various stress test analysis configurations that demonstrate the use of par rates in stress testing. Each example is described in the sections below where the section name is the example directory name. The corresponding expected output for each of the examples is given in `ExpectedOutput/Stress`. The idea of using par rates from the *main curve configuration* or redefined implied par rates from a separate *par curve configuration* is identical to that described in [Par Rates in Sensitivity Analysis](#par-rates-in-sensitivity-analysis) above. The XML configuration of the par curves is described in the ORE User Guide in the section *Direct Par Stress Analysis*.

### Example: `OriginalCurves`

This example defines two ad-hoc stress test scenarios in the `stress_test.xml` file. All `DiscountCurves` and `IndexCurves` stresses are in terms of par rates. The main point is that this example defines stress scenarios in terms of the par rates configured in the main curve configuration file, `Input/SharedInputs/curveconfig.xml`, i.e. in terms of the *original* curve configuration definitions.

The example `OriginalCurvesMultiThreaded` is the exact same example except that `nThreads` is set to `2` in `ore.xml` to test that the multi-threaded valuation engine works with par rates and produces the same results as the single-threaded valuation engine.

### Example: `RedefinedCurves`

This is the analogue of the `PointwiseRedefined` example for sensitivity analysis. Again, a new parameter `parCurveConfigFile` is provided in the `stress` `Analytic` section of the ORE XML configuration file. This parameter gives the path to the *par curve configuration* file discussed in the section [Par Rates in Sensitivity Analysis](#par-rates-in-sensitivity-analysis) above. This *par curve configuration* file redefines the base curve to be stressed using the existing *original bootstrapped curve* from the *main curve configuration* file. The *par curve configuration* file works as an override. If a curve configuration for a given curve is not provided in this file, the curve configuration is taken from the *main curve configuration* file. The main point in this example is that the shifts defined in the `stress_test.xml` file are in terms of the redefined par rates from the *par curve configuration*. We use the same ISDA SIMM CRIF style redefinition of the curves as is used in the `PointwiseRedefined` example.