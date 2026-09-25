# -*- coding: utf-8 -*-

"""
Copyright (C) 2026 AcadiaSoft, Inc.
All rights reserved.

Integration test for FormulaBasedCoupon and FormulaBasedLeg SWIG wrappers.
Tests SWIG exposure of:
1. CompiledFormula class, constructors, operators and math functions
2. FormulaBasedIndex and InterestRateIndexVector
3. FormulaBasedCoupon and FormulaBasedLeg builder
4. MCGaussianFormulaBasedCouponPricer and pricer attachment
"""

import unittest
import ORE as ql


class TestFormulaBasedCashflows(unittest.TestCase):
    """Test suite for QuantExt formula-based cashflow SWIG bindings."""

    def setUp(self) -> None:
        """Set up evaluation date and TARGET calendar."""
        self.calendar = ql.TARGET()
        self.settlement_date = ql.Date(23, ql.February, 2018)
        ql.Settings.instance().evaluationDate = self.settlement_date

    def test_compiled_formula_basic(self) -> None:
        """Test basic CompiledFormula construction."""
        v0 = ql.CompiledFormula.Variable(0)
        c1 = ql.CompiledFormula.Constant(0.03)
        self.assertIsNotNone(v0)
        self.assertIsNotNone(c1)

    def test_compiled_formula_operators(self) -> None:
        """Test math operators and functions on CompiledFormula."""
        v0 = ql.CompiledFormula.Variable(0)
        c1 = ql.CompiledFormula.Constant(0.03)

        # Test operators
        sum_f = v0 + c1
        diff_f = v0 - c1
        prod_f = v0 * c1
        div_f = v0 / c1
        neg_f = -v0

        self.assertIsNotNone(sum_f)
        self.assertIsNotNone(diff_f)
        self.assertIsNotNone(prod_f)
        self.assertIsNotNone(div_f)
        self.assertIsNotNone(neg_f)

        # Test math functions
        min_f = ql.min(v0, c1)
        max_f = ql.max(v0, c1)
        pow_f = ql.pow(v0, c1)
        abs_f = ql.abs(v0)
        exp_f = ql.exp(v0)
        log_f = ql.log(v0)
        gt_f = ql.gtZero(v0)
        geq_f = ql.geqZero(v0)

        self.assertIsNotNone(min_f)
        self.assertIsNotNone(max_f)
        self.assertIsNotNone(pow_f)
        self.assertIsNotNone(abs_f)
        self.assertIsNotNone(exp_f)
        self.assertIsNotNone(log_f)
        self.assertIsNotNone(gt_f)
        self.assertIsNotNone(geq_f)

    def test_python_builtin_dispatch(self) -> None:
        """Test wrapped math functions preserve Python built-in behavior."""
        self.assertEqual(ql.abs(-2), 2)
        self.assertEqual(ql.max(1, 2), 2)
        self.assertEqual(ql.max([1, 2]), 2)
        self.assertEqual(ql.min([1, 2]), 1)
        self.assertEqual(ql.pow(2, 3), 8)
        self.assertEqual(ql.pow(2, 3, 5), 3)
        self.assertEqual(ql.round(1.234, 1), 1.2)

    def test_random_variable_dispatch_is_preserved(self) -> None:
        """Test math wrappers still dispatch RandomVariable overloads."""
        rv = ql.RandomVariable(2, 1.0)
        self.assertEqual(ql.max(rv, 0.5)[0], 1.0)
        self.assertEqual(ql.min(rv, 0.5)[0], 0.5)
        self.assertEqual(ql.pow(rv, 2.0)[0], 1.0)
        self.assertEqual(ql.abs(rv)[0], 1.0)
        self.assertIsInstance(ql.round(rv, 0.5), ql.RandomVariable)

    def test_formula_based_index_class_exposed(self) -> None:
        """Test FormulaBasedIndex class is accessible from Python."""
        self.assertTrue(
            hasattr(ql, "FormulaBasedIndex"),
            "FormulaBasedIndex not exposed to Python",
        )

    def test_formula_based_coupon_class_exposed(self) -> None:
        """Test FormulaBasedCoupon class is accessible from Python."""
        self.assertTrue(
            hasattr(ql, "FormulaBasedCoupon"),
            "FormulaBasedCoupon not exposed to Python",
        )

    def test_formula_based_leg_builder_accessible(self) -> None:
        """Test FormulaBasedLeg builder function is accessible."""
        self.assertTrue(
            hasattr(ql, "FormulaBasedLeg"),
            "FormulaBasedLeg not exposed to Python",
        )

    def test_formula_based_leg_and_pricing(self) -> None:
        """Test end-to-end pricing of a FormulaBasedLeg."""
        # Setup flat yield curve
        yts = ql.YieldTermStructureHandle(
            ql.FlatForward(
                self.settlement_date, 0.02, ql.Actual365Fixed()
            )
        )

        # Setup optionlet volatility structure
        ovt = ql.OptionletVolatilityStructureHandle(
            ql.ConstantOptionletVolatility(
                self.settlement_date,
                self.calendar,
                ql.Following,
                0.20,
                ql.Actual365Fixed(),
                ql.ShiftedLognormal,
                0.0,
            )
        )
        black_pricer = ql.BlackIborCouponPricer(ovt)

        # Indices and formula setup
        euribor6m = ql.Euribor(ql.Period(6, ql.Months), yts)

        indices = ql.InterestRateIndexVector()
        indices.push_back(euribor6m)

        v0 = ql.CompiledFormula.Variable(0)
        c1 = ql.CompiledFormula.Constant(0.03)
        formula = ql.min(v0, c1)

        index = ql.FormulaBasedIndex(
            "Euribor6M_Capped", indices, formula, self.calendar
        )

        # Schedule and leg creation
        schedule = ql.MakeSchedule(
            self.settlement_date + ql.Period(1, ql.Months),
            self.settlement_date + ql.Period(13, ql.Months),
            ql.Period(6, ql.Months),
        )
        fixing_date = index.fixingDate(schedule.startDate())
        self.assertGreater(fixing_date, self.settlement_date)

        leg = ql.FormulaBasedLeg(
            ql.EURCurrency(), schedule, index, [1000000.0]
        )

        # Pricing engine and maps setup
        ibor_pricers = ql.StringIborCouponPricerMap()
        ibor_pricers[euribor6m.name()] = black_pricer
        cms_pricers = ql.StringCmsCouponPricerMap()
        fx_vols = ql.StringBlackVolTermStructureHandleMap()
        correlation = ql.StringPairCorrelationTermStructureHandleMap()

        pricer = ql.MCGaussianFormulaBasedCouponPricer(
            "EUR", ibor_pricers, cms_pricers, fx_vols, correlation, yts, 1000
        )

        # Attach pricer and evaluate
        ql.setCouponPricer(leg, pricer)

        cf = leg[0]
        coupon = ql.as_coupon(cf)
        rate = coupon.rate()
        amount = coupon.amount()

        self.assertGreater(rate, 0.0)
        self.assertLessEqual(rate, 0.03)
        self.assertAlmostEqual(
            amount, coupon.nominal() * coupon.accrualPeriod() * rate, places=2
        )


if __name__ == "__main__":
    unittest.main()
