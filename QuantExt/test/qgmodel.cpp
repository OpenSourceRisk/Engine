/*
 Copyright (C) 2026 AcadiaSoft, Inc.
 All rights reserved.

 This file is part of ORE, a free-software/open-source library
 for transparent pricing and risk analysis - http://opensourcerisk.org

 ORE is free software: you can redistribute it and/or modify it
 under the terms of the Modified BSD License.  You should have received a
 copy of the license along with this program.
 The license is also available online at <http://opensourcerisk.org>

 This program is distributed on the basis that it will form a useful
 contribution to risk analytics and model standardisation, but WITHOUT
 ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 FITNESS FOR A PARTICULAR PURPOSE. See the license for more details.
*/

#include "toplevelfixture.hpp"
#include "utilities.hpp"

#include <boost/test/unit_test.hpp>

#include <qle/methods/multipathgeneratorbase.hpp>
#include <qle/models/modelimpliedyieldtermstructure.hpp>
#include <qle/models/qgconstantparametrization.hpp>
#include <qle/models/qgmodel.hpp>
#include <qle/pricingengines/analyticqgswaptionengine.hpp>

#include <ql/currencies/america.hpp>
#include <ql/exercise.hpp>
#include <ql/indexes/ibor/sofr.hpp>
#include <ql/instruments/swaption.hpp>
#include <ql/pricingengines/swap/discountingswapengine.hpp>
#include <ql/termstructures/yield/flatforward.hpp>
#include <ql/time/calendars/unitedstates.hpp>
#include <ql/time/daycounters/thirty360.hpp>

#include <boost/accumulators/accumulators.hpp>
#include <boost/accumulators/statistics/error_of_mean.hpp>
#include <boost/accumulators/statistics/mean.hpp>
#include <boost/accumulators/statistics/stats.hpp>


#include <qle/models/hwconstantparametrization.hpp>
#include <qle/models/hwmodel.hpp>
#include <qle/pricingengines/analytichwswaptionengine.hpp>

using namespace QuantLib;
using namespace QuantExt;
using namespace boost::accumulators;

BOOST_FIXTURE_TEST_SUITE(QuantExtTestSuite, qle::test::TopLevelFixture)

BOOST_AUTO_TEST_SUITE(QGnfTest)

namespace {
struct TestData {
    TestData()
        : evalDate(22, July, 2026), yts(ext::make_shared<FlatForward>(evalDate, 0.02, Actual365Fixed())),
          usdSofr(ext::make_shared<Sofr>(yts)), cal(usdSofr->fixingCalendar()),
          effectiveDate(cal.advance(evalDate, 2 * Days)), startDate(cal.advance(effectiveDate, 1 * Years)),
          maturityDate(cal.advance(startDate, 9 * Years)),
          fixedSchedule(startDate, maturityDate, 1 * Years, cal, ModifiedFollowing, ModifiedFollowing,
                        DateGeneration::Forward, false),
          floatingSchedule(startDate, maturityDate, 6 * Months, cal, ModifiedFollowing, ModifiedFollowing,
                           DateGeneration::Forward, false),
          underlying(ext::make_shared<OvernightIndexedSwap>(Swap::Type::Payer, 1.0, fixedSchedule, 0.02,
                                                            Thirty360(Thirty360::BondBasis), usdSofr)) {
        Settings::instance().evaluationDate() = evalDate;
        for (Size i = 0; i < 1; ++i) {
            exerciseDates.push_back(cal.advance(fixedSchedule[i], -2 * Days));
        }
        exercise = ext::make_shared<BermudanExercise>(exerciseDates, false);
        swaption = ext::make_shared<Swaption>(underlying, exercise);
    }
    SavedSettings backup;
    Date evalDate;
    Handle<YieldTermStructure> yts;
    ext::shared_ptr<OvernightIndex> usdSofr;
    Calendar cal;
    Date effectiveDate, startDate, maturityDate;
    Schedule fixedSchedule, floatingSchedule;
    ext::shared_ptr<FixedVsFloatingSwap> underlying;
    std::vector<Date> exerciseDates;
    ext::shared_ptr<Exercise> exercise;
    ext::shared_ptr<Swaption> swaption;
}; // TestData
} // namespace

BOOST_AUTO_TEST_CASE(test1fQqZeroBondPricingConstantParameters) {

    BOOST_TEST_MESSAGE("testing 1f QG zero bond pricing with constant parametrization...");

    TestData testData;

    const auto& curve = testData.yts;

    struct TestParam {
        double sigma;
        double kappa;
        double sigma1;
        double kappa1;
        double eta;
        double omega;
    };

    //                               sigma   kappa sigma1 kappa1 eta omega
    std::vector<TestParam> tests = {{0.0050, 0.03, 0.0050, 0.01, 0.0, 0.0},
                                    {0.0050, 0.03, 0.0050, 0.01, 1.0, 0.0},
                                    {0.0050, 0.03, 0.0050, 0.01, 1.0, 0.5}};

    for (auto const& test : tests) {

        Matrix sigma{{test.sigma}};
        Array kappa{test.kappa};
        Real sigma1{test.sigma1};
        Real kappa1{test.kappa1};
        Real eta{test.eta};
        Real omega{test.omega};

        auto qgParam = ext::make_shared<IrQGConstantParametrization>(USDCurrency(), curve, sigma, kappa, sigma1, kappa1,
                                                                     eta, omega);
        QGModel qgModel(qgParam, IrModel::Measure::BA, QGModel::Discretization::Euler, true, 0.04, 1e-6);

        constexpr double tol = 1E-4;
        constexpr double tol2 = 1E-32;

        BOOST_TEST_MESSAGE("   sigma = " << sigma(0, 0) << ", kappa = " << kappa[0] << ", sigma1 = " << sigma1
                                         << ", kappa1 = " << kappa1 << ", eta = " << eta << ", omega = " << omega);

        {
            BOOST_TEST_MESSAGE("   compare P(0,T) market versus model...");

            Real T = 0.0;
            Real T1 = 10.0;
            Real ht = 0.001;
            while (T < T1 + tol) {
                BOOST_CHECK_CLOSE(curve->discount(T), qgModel.discountBond(0, T, Array(2, 0.0)), tol);
                T += ht;
            }
        }

        {

            if (eta == 0.0) {

                BOOST_TEST_MESSAGE("   check that C and B[1] is zero for eta = 0...");

                Real T = 0.0;
                Real T1 = 10.0;
                Real ht = 0.25;

                while (T < T1 + tol) {
                    Real t = 0.0;
                    while (t <= T) {
                        for (Size i = 0; i < qgParam->n() + 1; ++i)
                            for (Size j = 0; j < qgParam->n() + 1; ++j)
                                BOOST_CHECK_SMALL(qgModel.C(t, T)(i, j), tol2);
                        BOOST_CHECK_SMALL(qgModel.B(t, T)[qgParam->n()], tol2);
                        t += ht;
                    }
                    T += ht;
                }
            }
        }

        {

            // debug output: a, A, B, C

            // BOOST_TEST_MESSAGE("t,T,A,B0,B1,C00,C10,C01,C11");

            // Real T = 0.0;
            // Real T1 = 10.0;
            // Real ht = 0.25;

            // while (T < T1) {
            //     Real t = 0.0;
            //     while (t <= T) {
            //         BOOST_TEST_MESSAGE(t << "," << T << "," << qgModel.A(t, T) << "," << qgModel.B(t, T)[0] << ","
            //                              << qgModel.B(t, T)[1] << "," << qgModel.C(t, T)(0, 0) << ","
            //                              << qgModel.C(t, T)(1, 0) << "," << qgModel.C(t, T)(0, 1) << ","
            //                              << qgModel.C(t, T)(1, 1));
            //         t += ht;
            //     }
            //     BOOST_TEST_MESSAGE("");
            //     T += ht;
            // }

            // BOOST_TEST_MESSAGE("t,a,int_a");

            // T = 0.0;
            // T1 = 10.0;
            // ht = 0.01;

            // while (T < T1) {
            //     BOOST_TEST_MESSAGE(T << "," << qgModel.a(T) << "," << qgModel.integral_a(T));
            //     T += ht;
            // }
        }

        {
            BOOST_TEST_MESSAGE("   check E_t( P(t,T) / N(t)) = P(0,T) and E_t( 1 / N(t)) = P(0,t)");

            auto qgProcess = qgModel.stateProcess();

            Size n = 2 << 14;
            Size seed = 23;
            Time t = 5.0;
            Time T = 10.0;
            Size steps = static_cast<Size>(t * 24.0);
            TimeGrid grid(t, steps);

            auto pgQg = makeMultiPathGenerator(SequenceType::SobolBrownianBridge, qgProcess, grid, seed);

            accumulator_set<double, stats<tag::mean, tag::error_of<tag::mean>>> s1, s2, s3, s4;

            for (Size i = 0; i < n; ++i) {

                auto p = pgQg->next().value;

                Array x(3);
                x[0] = p[0].back();
                x[1] = p[1].back();
                x[2] = p[2].back();

                s1(qgModel.discountBond(t, T, x) / qgModel.numeraire(t, x));
                s2(1.0 / qgModel.numeraire(t, x));
            }

            BOOST_TEST_MESSAGE("     market   : " << curve->discount(T));
            BOOST_TEST_MESSAGE("     model    : " << mean(s1) << " +- " << error_of<tag::mean>(s1));
            BOOST_TEST_MESSAGE("     market2  : " << curve->discount(t));
            BOOST_TEST_MESSAGE("     model2   : " << mean(s2) << " +- " << error_of<tag::mean>(s2));

            BOOST_CHECK_SMALL(std::abs(mean(s1) - curve->discount(T)), error_of<tag::mean>(s1));
            BOOST_CHECK_SMALL(std::abs(mean(s2) - curve->discount(t)), error_of<tag::mean>(s2));
        }
    } // loop over tests
}

BOOST_AUTO_TEST_CASE(test1fQqSwaptionPricingConstantParameters) {

    BOOST_TEST_MESSAGE("testing 1f QG swaption pricing with constant parametrization...");

    TestData testData;

    const auto& curve = testData.yts;

    struct TestParam {
        double sigma;
        double kappa;
        double sigma1;
        double kappa1;
        double eta;
        double omega;
    };

    //                               sigma   kappa sigma1 kappa1 eta omega
    std::vector<TestParam> tests = {{0.0050, 0.03, 0.0050, 0.01, 0.0, 0.0},
                                    {0.0050, 0.03, 0.0050, 0.01, 1.0, 0.0},
                                    {0.0050, 0.03, 0.0050, 0.01, 1.0, 0.5}};

    for (auto const& test : tests) {

        Matrix sigma{{test.sigma}};
        Array kappa{test.kappa};
        Real sigma1{test.sigma1};
        Real kappa1{test.kappa1};
        Real eta{test.eta};
        Real omega{test.omega};

        auto qgParam = ext::make_shared<IrQGConstantParametrization>(USDCurrency(), curve, sigma, kappa, sigma1, kappa1,
                                                                     eta, omega);

        Handle<QGModel> qgModel(
            ext::make_shared<QGModel>(qgParam, IrModel::Measure::BA, QGModel::Discretization::Euler, true, 0.04, 1e-6));

        BOOST_TEST_MESSAGE("   sigma = " << sigma(0, 0) << ", kappa = " << kappa[0] << ", sigma1 = " << sigma1
                                         << ", kappa1 = " << kappa1 << ", eta = " << eta << ", omega = " << omega);

        {
            BOOST_TEST_MESSAGE("   check one-step mc swaption pricing against simulated swaption value");

            auto& swaption = testData.swaption;

            // analyical pricing
            auto analyticMcEngine = ext::make_shared<AnalyticQGSwaptionEngine>(qgModel, 1 << 13, curve);
            swaption->setPricingEngine(analyticMcEngine);
            Real analyticNpv = swaption->NPV();

            BOOST_TEST_MESSAGE("   analytic npv = " << analyticNpv);

            // alternative hw pricing
            auto hwParam = ext::make_shared<IrHwConstantParametrization>(USDCurrency(), curve, sigma, kappa);
            Handle<HwModel> hwModel(
                ext::make_shared<HwModel>(hwParam, IrModel::Measure::BA, HwModel::Discretization::Euler, true));
            auto analyticMcEngineHw = ext::make_shared<AnalyticHwSwaptionEngine>(hwModel, curve);
            swaption->setPricingEngine(analyticMcEngineHw);
            Real analyticNpvHw = swaption->NPV();

            BOOST_TEST_MESSAGE("   analytic npv hw = " << analyticNpvHw);

            // extract swaption data for mc pricing below
            Real effectiveFixedRate = testData.underlying->fixedRate();
            Real T0 = curve->timeFromReference(testData.fixedSchedule[0]);
            std::vector<Real> fixedPaymentTimes, fixedAccrualFractions;
            Real annuity = 0.0;
            for (auto const& c : testData.underlying->fixedLeg()) {
                if (auto cpn = ext::dynamic_pointer_cast<Coupon>(c)) {
                    fixedPaymentTimes.push_back(curve->timeFromReference(c->date()));
                    fixedAccrualFractions.push_back(cpn->accrualPeriod());
                    annuity += fixedAccrualFractions.back() * curve->discount(fixedPaymentTimes.back());
                }
            }
            Size N = fixedPaymentTimes.size();

            auto qgProcess = qgModel->stateProcess();

            Size n = 2 << 14;
            Size seed = 23;
            Time t = curve->timeFromReference(testData.exerciseDates.front());
            Size steps = static_cast<Size>(t * 24.0);
            TimeGrid grid(t, steps);

            auto pgQg = makeMultiPathGenerator(SequenceType::SobolBrownianBridge, qgProcess, grid, seed);

            accumulator_set<double, stats<tag::mean, tag::error_of<tag::mean>>> s1;

            for (Size i = 0; i < n; ++i) {

                auto p = pgQg->next().value;

                Array x(3);
                x[0] = p[0].back();
                x[1] = p[1].back();
                x[2] = p[2].back();

                Real A = 0.0;
                for (Size k = 0; k < N; ++k) {
                    A += fixedAccrualFractions[k] * qgModel->discountBond(T0, fixedPaymentTimes[k], x, curve);
                }

                Real S = (1.0 - qgModel->discountBond(T0, fixedPaymentTimes[N - 1], x, curve)) / A;

                s1(std::max(0.0, S - effectiveFixedRate));
            }

            Real mcNpv = annuity * mean(s1);
            Real mcErr = annuity * error_of<tag::mean>(s1);

            BOOST_TEST_MESSAGE("     mc  npv  : " << mcNpv << " +- " << mcErr);

            BOOST_CHECK_SMALL(std::abs(analyticNpv - mcNpv), mcErr);
        }
    } // loop over tests
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE_END()
