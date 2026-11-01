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
#include <qle/models/hwconstantparametrization.hpp>
#include <qle/models/hwmodel.hpp>
#include <qle/models/modelimpliedyieldtermstructure.hpp>
#include <qle/models/qgconstantparametrization.hpp>
#include <qle/models/qgmodel.hpp>
#include <qle/models/qgpiecewiseparametrization.hpp>
#include <qle/models/qgpiecewisestatisticalparametrization.hpp>
#include <qle/pricingengines/analytichwswaptionengine.hpp>
#include <qle/pricingengines/analyticqgswaptionengine.hpp>

#include <ql/currencies/america.hpp>
#include <ql/exercise.hpp>
#include <ql/indexes/ibor/sofr.hpp>
#include <ql/instruments/swaption.hpp>
#include <ql/pricingengines/swap/discountingswapengine.hpp>
#include <ql/quotes/simplequote.hpp>
#include <ql/termstructures/yield/flatforward.hpp>
#include <ql/time/calendars/unitedstates.hpp>
#include <ql/time/daycounters/thirty360.hpp>

#include <boost/accumulators/accumulators.hpp>
#include <boost/accumulators/statistics/error_of_mean.hpp>
#include <boost/accumulators/statistics/mean.hpp>
#include <boost/accumulators/statistics/stats.hpp>

using namespace QuantLib;
using namespace QuantExt;
using namespace boost::accumulators;

BOOST_FIXTURE_TEST_SUITE(QuantExtTestSuite, qle::test::TopLevelFixture)

BOOST_AUTO_TEST_SUITE(QGnfTest)

namespace {
template <class Model> struct CountingDiscountBondModel : Model {
    using Model::Model;
    Array precomputeDiscountBondParameters(
        Time t, Time T, const Handle<YieldTermStructure>& curve = Handle<YieldTermStructure>()) const override {
        ++precomputations;
        return Model::precomputeDiscountBondParameters(t, T, curve);
    }
    mutable Size precomputations = 0;
};

struct TestData {
    TestData()
        : evalDate(22, July, 2026), yts(ext::make_shared<FlatForward>(evalDate, 0.02, Actual365Fixed())),
          usdSofr(ext::make_shared<Sofr>(yts)), cal(usdSofr->fixingCalendar()),
          effectiveDate(cal.advance(evalDate, 2 * Days)), startDate(cal.advance(effectiveDate, 5 * Years)),
          maturityDate(cal.advance(startDate, 14 * Years)),
          fixedSchedule(startDate, maturityDate, 1 * Years, cal, ModifiedFollowing, ModifiedFollowing,
                        DateGeneration::Forward, false),
          floatingSchedule(startDate, maturityDate, 6 * Months, cal, ModifiedFollowing, ModifiedFollowing,
                           DateGeneration::Forward, false) {
        Settings::instance().evaluationDate() = evalDate;
        for (Size i = 0; i < 1; ++i) {
            exerciseDates.push_back(cal.advance(fixedSchedule[i], -2 * Days));
        }
        exercise = ext::make_shared<EuropeanExercise>(exerciseDates.front());
        for (Real strike = 0.0; strike < 0.0401; strike += 0.0050) {
            underlying.push_back(ext::make_shared<OvernightIndexedSwap>(
                strike < 0.0201 ? Swap::Type::Receiver : Swap::Type::Payer, 1.0, fixedSchedule, strike,
                Thirty360(Thirty360::BondBasis), usdSofr));
            swaption.push_back(ext::make_shared<Swaption>(underlying.back(), exercise));
        }
    }
    SavedSettings backup;
    Date evalDate;
    Handle<YieldTermStructure> yts;
    ext::shared_ptr<OvernightIndex> usdSofr;
    Calendar cal;
    Date effectiveDate, startDate, maturityDate;
    Schedule fixedSchedule, floatingSchedule;
    std::vector<ext::shared_ptr<FixedVsFloatingSwap>> underlying;
    std::vector<Date> exerciseDates;
    ext::shared_ptr<Exercise> exercise;
    std::vector<ext::shared_ptr<Swaption>> swaption;
}; // TestData
} // namespace

BOOST_AUTO_TEST_CASE(testInitialShortRate) {
    TestData data;
    auto parametrization = ext::make_shared<IrQGConstantParametrization>(
        USDCurrency(), data.yts, Matrix{{0.0030, 0.0020}, {0.0020, 0.0010}}, Array{0.03, 0.02},
        0.0050, 0.01, 50.0, 0.0);
    QGModel model(parametrization);
    BOOST_CHECK_SMALL(model.a(0.0), 1.0E-15);
    BOOST_CHECK_CLOSE(model.shortRate(0.0, model.stateProcess()->initialValues()),
                      data.yts->forwardRate(0.0, 0.0, Continuous).rate(), 1.0E-10);
}

BOOST_AUTO_TEST_CASE(testHwQgDiscountBondPrecomputation) {
    const Date today(22, July, 2026);
    auto rate = ext::make_shared<SimpleQuote>(0.02);
    auto targetRate = ext::make_shared<SimpleQuote>(0.04);
    Handle<YieldTermStructure> curve(ext::make_shared<FlatForward>(today, Handle<Quote>(rate), Actual365Fixed()));
    RelinkableHandle<YieldTermStructure> targetCurve(
        ext::make_shared<FlatForward>(today, Handle<Quote>(targetRate), Actual365Fixed()));

    auto checkModel = [&](const auto& model) {
        targetCurve.linkTo(ext::make_shared<FlatForward>(today, Handle<Quote>(targetRate), Actual365Fixed()));
        BOOST_CHECK(model->supportsDiscountBondPrecomputation());
        const Size dimension = model->n();
        for (const auto& discountCurve : {Handle<YieldTermStructure>(), curve, Handle<YieldTermStructure>(targetCurve)}) {
            for (Time t : {0.0, 0.37, 1.0}) {
                for (Time T : {t, t == 0.0 ? t : t + 1.0E-15, t + 0.83, t + 2.0}) {
                    const Array parameters = model->precomputeDiscountBondParameters(t, T, discountCurve);
                    for (Real level : {-0.03, 0.0, 0.02}) {
                        Array state(dimension);
                        for (Size i = 0; i < dimension; ++i)
                            state[i] = (i % 2 == 0 ? 1.0 : -0.5) * level;
                        BOOST_CHECK_CLOSE(model->discountBond(parameters, state),
                                          model->discountBond(t, T, state, discountCurve), 1.0E-10);
                    }
                }
            }
        }
        BOOST_CHECK_THROW(model->precomputeDiscountBondParameters(-1.0, 2.0), Error);
        BOOST_CHECK_THROW(model->precomputeDiscountBondParameters(2.0, 1.0), Error);
        BOOST_CHECK_THROW(model->discountBond(Array(), Array(dimension, 0.0)), Error);
        const Array parameters = model->precomputeDiscountBondParameters(0.5, 1.0);
        BOOST_CHECK_THROW(model->discountBond(parameters, Array()), Error);

        Handle<IrModel> handle(model);
        ModelImpliedYieldTermStructure cached(handle, Actual365Fixed(), true);
        ModelImpliedYtsFwdFwdCorrected cachedFwd(handle, targetCurve, Actual365Fixed(), true);
        cached.enableCache(3);
        cachedFwd.enableCache(2);
        auto checkCurves = [&]() {
            for (Real level : {-0.01, 0.0, 0.02}) {
                const Array state(dimension, level);
                for (Time t : {0.0, 0.37, 1.0}) {
                    cached.move(t, state);
                    cachedFwd.move(t, state);
                    for (Time tenor : {0.0, 0.83, 2.0}) {
                        BOOST_CHECK_CLOSE(cached.discount(tenor), model->discountBond(t, t + tenor, state), 1.0E-10);
                        const Real expectedFwd = t == 0.0 ? targetCurve->discount(tenor)
                                                        : model->discountBond(t, t + tenor, state, targetCurve);
                        BOOST_CHECK_CLOSE(cachedFwd.discount(tenor), expectedFwd, 1.0E-10);
                    }
                }
            }
        };
        checkCurves();
        const Size calls = model->precomputations;
        checkCurves();
        BOOST_CHECK_EQUAL(model->precomputations, calls);
        cached.move(0.0, Array(dimension, 0.01));
        cached.discount(0.0);
        BOOST_CHECK_THROW(cached.discount(1.23), Error);
        cached.move(0.0, Array(dimension, 0.01));
        cached.discount(0.0);
        BOOST_CHECK_CLOSE(cached.discount(0.83), model->discountBond(0.0, 0.83, Array(dimension, 0.01)), 1.0E-10);
        auto checkInvalidation = [&]() {
            const Size before = model->precomputations;
            checkCurves();
            BOOST_CHECK_GT(model->precomputations, before);
        };
        rate->setValue(rate->value() + 0.001);
        checkInvalidation();
        targetRate->setValue(targetRate->value() + 0.001);
        checkInvalidation();
        targetCurve.linkTo(ext::make_shared<FlatForward>(today, 0.05, Actual365Fixed()));
        checkInvalidation();
        Array params = model->params();
        params[0] *= 1.1;
        model->setParams(params);
        checkInvalidation();
        cached.enableCache(0);
        cachedFwd.enableCache(0);
        const Size before = model->precomputations;
        checkCurves();
        BOOST_CHECK_EQUAL(model->precomputations, before);

        ModelImpliedYtsFwdFwdCorrected dated(handle, targetCurve, Actual365Fixed());
        dated.enableCache(2);
        for (Size path = 0; path < 2; ++path) {
            const Size beforePath = model->precomputations;
            const Array state(dimension, 0.01 * path);
            for (const Date date : {today + 180, today + 365}) {
                dated.move(date, state);
                const Time t = curve->timeFromReference(date);
                for (Time tenor : {0.83, 2.0})
                    BOOST_CHECK_CLOSE(dated.discount(tenor),
                                      model->discountBond(t, t + tenor, state, targetCurve), 1.0E-10);
            }
            if (path == 1)
                BOOST_CHECK_EQUAL(model->precomputations, beforePath);
        }
    };

    for (Size factors : {1, 2}) {
        const Matrix sigma = factors == 1 ? Matrix{{0.005}} : Matrix{{0.003, 0.002}, {0.002, 0.001}};
        const Array kappa = factors == 1 ? Array{0.03} : Array{0.03, 0.02};
        checkModel(ext::make_shared<CountingDiscountBondModel<HwModel>>(
            ext::make_shared<IrHwConstantParametrization>(USDCurrency(), curve, sigma, kappa)));
        checkModel(ext::make_shared<CountingDiscountBondModel<QGModel>>(
            ext::make_shared<IrQGConstantParametrization>(USDCurrency(), curve, sigma, kappa, 0.005, 0.01, 50.0, 0.5)));
    }
}

BOOST_AUTO_TEST_CASE(testQqZeroBondPricingConstantParameters) {

    BOOST_TEST_MESSAGE("testing 1f, 2f QG zero bond pricing with constant parametrization...");

    TestData testData;

    const auto& curve = testData.yts;

    struct TestParam {
        Matrix sigma;
        Array kappa;
        double sigma1;
        double kappa1;
        double eta;
        double omega;
    };

    //  sigma        kappa  sigma1 kappa1 eta omega
    std::vector<TestParam> tests = {
        {{{0.0050}}, {0.03}, 0.0050, 0.01, 0.0, 0.0},
        {{{0.0050}}, {0.03}, 0.0050, 0.01, 50.0, 0.0},
        {{{0.0050}}, {0.03}, 0.0050, 0.01, 50.0, 0.5},
        {{{0.0050}}, {0.03}, 0.0050, 0.01, 50.0, 1.0},
        {{{0.0030, 0.0020}, {0.0020, 0.0010}}, {0.03, 0.02}, 0.0050, 0.01, 0.0, 0.0},
        {{{0.0030, 0.0020}, {0.0020, 0.0010}}, {0.03, 0.02}, 0.0050, 0.01, 50.0, 0.0},
        {{{0.0030, 0.0020}, {0.0020, 0.0010}}, {0.03, 0.02}, 0.0050, 0.01, 50.0, 0.5},
        {{{0.0030, 0.0020}, {0.0020, 0.0010}}, {0.03, 0.02}, 0.0050, 0.01, 50.0, 1.0},
        {{{0.0030, 0.0020}}, {0.03, 0.02}, 0.0050, 0.01, 50.0, 0.0},
        {{{0.0030, 0.0020}}, {0.03, 0.02}, 0.0050, 0.01, 50.0, 0.5},
        {{{0.0030, 0.0020}}, {0.03, 0.02}, 0.0050, 0.01, 50.0, 1.0}
    };

    Real tStepSize = 0.04;   // 0.01 for more accuracy, especially for time-dep parameters
    Size n = 1 << 13;        // 1 << 19 for better convergence
    Size nStepsPerYear = 24; // 96 for better convergence

    for (auto const& test : tests) {

        auto qgParam = ext::make_shared<IrQGConstantParametrization>(USDCurrency(), curve, test.sigma, test.kappa, test.sigma1, test.kappa1,
                                                                     test.eta, test.omega);
        QGModel qgModel(qgParam, IrModel::Measure::BA, QGModel::Discretization::Euler, true, tStepSize, 1e-6);

        constexpr double tol = 1E-4;
        constexpr double tol2 = 1E-32;

        BOOST_TEST_MESSAGE("   sigma = " << test.sigma << "   kappa = " << test.kappa << ", sigma1 = " << test.sigma1
                                         << ", kappa1 = " << test.kappa1 << ", eta = " << test.eta
                                         << ", omega = " << test.omega);

        {
            BOOST_TEST_MESSAGE("   compare P(0,T) market versus model...");

            Real T = 0.0;
            Real T1 = 10.0;
            Real ht = 0.001;
            while (T < T1 + tol) {
                BOOST_CHECK_CLOSE(curve->discount(T),
                                  qgModel.discountBond(0, T, Array(qgModel.n() + qgModel.n_aux(), 0.0)), tol);
                T += ht;
            }
        }

        {

            if (test.eta == 0.0) {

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
            BOOST_TEST_MESSAGE("   check E_t( P(t,T) / N(t)) = P(0,T) and E_t( 1 / N(t)) = P(0,t)");

            auto qgProcess = qgModel.stateProcess();

            Size seed = 23;
            Time t = 5.0;
            Time T = 10.0;
            Size steps = static_cast<Size>(t * nStepsPerYear);
            TimeGrid grid(t, steps);

            auto pgQg = makeMultiPathGenerator(SequenceType::SobolBrownianBridge, qgProcess, grid, seed);

            accumulator_set<double, stats<tag::mean, tag::error_of<tag::mean>>> s1, s2, s3, s4;

            Array x(qgModel.n() + qgModel.n_aux());

            for (Size i = 0; i < n; ++i) {

                auto p = pgQg->next().value;

                for (Size k = 0; k < x.size(); ++k) {
                    x[k] = p[k].back();
                }

                s1(qgModel.discountBond(t, T, x) / qgModel.numeraireRatio(t, x));
                s2(1.0 / qgModel.numeraireRatio(t, x));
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

BOOST_AUTO_TEST_CASE(testQqSwaptionPricingConstantParameters) {

    BOOST_TEST_MESSAGE("testing 1f, 2f QG swaption pricing with constant parametrization...");

    TestData testData;

    const auto& curve = testData.yts;

    struct TestParam {
        Matrix sigma;
        Array kappa;
        double sigma1;
        double kappa1;
        double eta;
        double omega;
    };

    //    sigma        kappa  sigma1 kappa1 eta omega
    std::vector<TestParam> tests = {
        {{{0.0050}}, {0.03}, 0.0050, 0.01, 0.0, 0.0},
        {{{0.0050}}, {0.03}, 0.0050, 0.01, 50.0, 0.0},
        {{{0.0050}}, {0.03}, 0.0050, 0.01, 50.0, 0.5},
        {{{0.0050}}, {0.03}, 0.0050, 0.01, 50.0, 1.0},
        {{{0.0050, 0.0000}, {0.0000, 0.0000}}, {0.03, 0.02}, 0.0050, 0.01, 0.0, 0.0},
        {{{0.0030, 0.0020}, {0.0020, 0.0010}}, {0.03, 0.02}, 0.0050, 0.01, 50.0, 0.0},
        {{{0.0030, 0.0020}, {0.0020, 0.0010}}, {0.03, 0.02}, 0.0050, 0.01, 50.0, 0.5},
        {{{0.0030, 0.0020}, {0.0020, 0.0010}}, {0.03, 0.02}, 0.0050, 0.01, 50.0, 1.0},
        {{{0.0030, 0.0020}}, {0.03, 0.02}, 0.0050, 0.01, 50.0, 0.0},
        {{{0.0030, 0.0020}}, {0.03, 0.02}, 0.0050, 0.01, 50.0, 0.5},
        {{{0.0030, 0.0020}}, {0.03, 0.02}, 0.0050, 0.01, 50.0, 1.0}
    };

    Real tStepSize = 0.16;   // 0.04 or 0.01 for more accuracy, especially for time-dep parameters
    Size n = 1 << 11;        // 1 << 13 or 1 << 19 for better convergence
    Size nStepsPerYear = 24; // 96 for better convergence

    constexpr double tol = 1E-3;


    for (auto const& test : tests) {

        auto qgParam = ext::make_shared<IrQGConstantParametrization>(USDCurrency(), curve, test.sigma, test.kappa, test.sigma1, test.kappa1,
                                                                     test.eta, test.omega);
        auto hwParam = ext::make_shared<IrHwConstantParametrization>(USDCurrency(), curve, test.sigma, test.kappa);

        Handle<QGModel> qgModel(ext::make_shared<QGModel>(qgParam, IrModel::Measure::BA, QGModel::Discretization::Euler,
                                                          true, tStepSize, 1e-6));

        Handle<HwModel> hwModel(
            ext::make_shared<HwModel>(hwParam, IrModel::Measure::BA, HwModel::Discretization::Euler, true));

        BOOST_TEST_MESSAGE("   sigma = " << test.sigma << "   kappa = " << test.kappa << ", sigma1 = " << test.sigma1
                                         << ", kappa1 = " << test.kappa1 << ", eta = " << test.eta
                                         << ", omega = " << test.omega);

        {

            std::vector<Real> strike;
            std::vector<Real> qgivol;
            std::vector<Real> qgmcivol;
            std::vector<Real> hwivol;
            std::vector<Real> hwmcivol;

            for (Size trade = 0; trade < testData.swaption.size(); ++trade) {

                BOOST_TEST_MESSAGE("   check one-step mc swaption pricing against simulated swaption value, trade #"
                                   << trade);

                auto& swaption = testData.swaption[trade];

                // qg analyical pricing
                auto analyticMcEngine = ext::make_shared<AnalyticQGSwaptionEngine>(qgModel, n, curve);
                swaption->setPricingEngine(analyticMcEngine);
                Real analyticQgNpv = swaption->NPV();
                Real analyticQgIvol =
                    swaption->impliedVolatility(analyticQgNpv, curve, 0.0050, 1e-5, 100, 1e-7, 0.02, Normal);

                // hw analytical pricing
                auto analyticHwEngine = ext::make_shared<AnalyticHwSwaptionEngine>(hwModel, curve);
                swaption->setPricingEngine(analyticHwEngine);
                Real analyticHwNpv = swaption->NPV();
                Real analyticHwIvol =
                    swaption->impliedVolatility(analyticHwNpv, curve, 0.0050, 1e-5, 100, 1e-7, 0.02, Normal);

                // extract swaption data for mc pricing below
                Real effectiveFixedRate = testData.underlying[trade]->fixedRate();
                Real multiplier = swaption->type() == Swap::Type::Payer ? 1.0 : -1.0;
                Real T0 = curve->timeFromReference(testData.fixedSchedule[0]);
                std::vector<Real> fixedPaymentTimes, fixedAccrualFractions;
                for (auto const& c : testData.underlying[trade]->fixedLeg()) {
                    if (auto cpn = ext::dynamic_pointer_cast<Coupon>(c)) {
                        fixedPaymentTimes.push_back(curve->timeFromReference(c->date()));
                        fixedAccrualFractions.push_back(cpn->accrualPeriod());
                    }
                }
                Size N = fixedPaymentTimes.size();

                auto qgProcess = qgModel->stateProcess();
                auto hwProcess = hwModel->stateProcess();

                Size seed = 23;
                Time t = curve->timeFromReference(testData.exerciseDates.front());
                Size steps = static_cast<Size>(t * nStepsPerYear);
                TimeGrid grid(t, steps);

                auto pgQg = makeMultiPathGenerator(SequenceType::SobolBrownianBridge, qgProcess, grid, seed);
                auto pgHw = makeMultiPathGenerator(SequenceType::SobolBrownianBridge, hwProcess, grid, seed);

                accumulator_set<double, stats<tag::mean, tag::error_of<tag::mean>>> s1, s2;

                Array x(qgModel->n() + qgModel->n_aux());

                for (Size i = 0; i < n; ++i) {

                    {
                        // qg mc pricing

                        auto p = pgQg->next().value;

                        for (Size k = 0; k < x.size(); ++k) {
                            x[k] = p[k].back();
                        }

                        Real A = 0.0;
                        for (Size k = 0; k < N; ++k) {
                            A += fixedAccrualFractions[k] * qgModel->discountBond(T0, fixedPaymentTimes[k], x, curve);
                        }

                        Real S = (1.0 - qgModel->discountBond(T0, fixedPaymentTimes[N - 1], x, curve)) / A;

                        s1(std::max(0.0, A * multiplier * (S - effectiveFixedRate) / qgModel->numeraireRatio(t, x, curve)));
                    }

                    // {
                    //     // hw mc pricing

                    //     auto p = pgHw->next().value;

                    //     Array x(2);
                    //     x[0] = p[0].back();
                    //     x[1] = p[1].back();

                    //     Real A = 0.0;
                    //     for (Size k = 0; k < N; ++k) {
                    //         A += fixedAccrualFractions[k] * hwModel->discountBond(T0, fixedPaymentTimes[k], x,
                    //         curve);
                    //     }

                    //     Real S = (1.0 - hwModel->discountBond(T0, fixedPaymentTimes[N - 1], x, curve)) / A;

                    //     s2(std::max(0.0, A * multiplier * (S - effectiveFixedRate) / hwModel->numeraireRatio(t, x,
                    //     curve)));
                    // }
                }

                Real mcQgNpv = mean(s1);
                Real mcQgErr = error_of<tag::mean>(s1);
                Real mcQgIvol = swaption->impliedVolatility(mcQgNpv, curve, 0.0050, 1e-5, 100, 1e-7, 0.02, Normal);

                Real mcHwNpv = mean(s2);
                Real mcHwErr = error_of<tag::mean>(s2);
                Real mcHwIvol = 0.0;//swaption->impliedVolatility(mcHwNpv, curve, 0.0050, 1e-5, 100, 1e-7, 0.02, Normal);

                BOOST_TEST_MESSAGE("     strike        : " << effectiveFixedRate);
                BOOST_TEST_MESSAGE("     analytic qg npv  : " << analyticQgNpv);
                BOOST_TEST_MESSAGE("              qg ivol : " << analyticQgIvol);
                BOOST_TEST_MESSAGE("              hw npv  : " << analyticHwNpv);
                BOOST_TEST_MESSAGE("              hw ivol : " << analyticHwIvol);
                BOOST_TEST_MESSAGE("     mc       qg npv  : " << mcQgNpv << " +- " << mcQgErr);
                BOOST_TEST_MESSAGE("              qg ivol : " << mcQgIvol);
                BOOST_TEST_MESSAGE("              hw npv  : " << mcHwNpv << " +- " << mcHwErr);
                BOOST_TEST_MESSAGE("              hw ivol : " << mcHwIvol);

                strike.push_back(effectiveFixedRate);
                hwivol.push_back(analyticHwIvol);
                hwmcivol.push_back(mcHwIvol);
                qgivol.push_back(analyticQgIvol);
                qgmcivol.push_back(mcQgIvol);

                // check analytic vs. mc qg npv

                BOOST_CHECK_SMALL(std::abs(analyticQgNpv - mcQgNpv), mcQgErr);

                // if eta is zero, check analytic qg vs analytic hw npv

                if (QuantLib::close_enough(test.eta, 0.0)) {
                    BOOST_CHECK_SMALL(std::abs(analyticQgNpv - analyticHwNpv), tol);
                }
            }

            BOOST_TEST_MESSAGE("strike,hwivol,hwmcivol,qgivol,qgmcivol");
            for (Size i = 0; i < strike.size(); ++i) {
                BOOST_TEST_MESSAGE(strike[i] << "," << hwivol[i] << "," << hwmcivol[i] << "," << qgivol[i] << ","
                                             << qgmcivol[i]);
            }
        }
    } // loop over tests
}

BOOST_AUTO_TEST_CASE(testQqPiecewiseParametrization) {

    BOOST_TEST_MESSAGE("testing 1f, 2f QG zero bond and swaption pricing with piecewise constant parametrization...");

    TestData testData;

    const auto& curve = testData.yts;

    Array times{1.0, 2.0, 3.0};

    std::vector<Matrix> sigma = {{{0.0030, 0.0020}, {0.0020, 0.0010}},
                                 {{0.0010, 0.0005}, {0.0010, 0.0001}},
                                 {{0.0040, 0.0010}, {0.0010, 0.0020}},
                                 {{0.0050, 0.0010}, {0.0010, 0.0020}}};
    std::vector<Array> kappa = {{0.03, 0.02}, {0.02, 0.0}, {0.01, 0.0}, {0.02, 0.04}};

    std::vector<Real> sigma1 = {0.0050, 0.0040, 0.0030, 0.0060};
    std::vector<Real> kappa1 = {0.03, 0.02, 0.01, 0.0};
    std::vector<Real> eta = {50.0, 40.0, 60.0, 50.0};
    std::vector<Real> omega = {0.10, 0.10, 0.10, 0.10};

    auto qgParam = ext::make_shared<IrQGPiecewiseParametrization>(USDCurrency(), curve, times, sigma, kappa, sigma1,
                                                                  kappa1, eta, omega);

    Real tStepSize = 0.04;   // 0.01 for more accuracy, especially for time-dep parameters
    Size n = 1 << 13;        // 1 << 19 for better convergence
    Size nStepsPerYear = 24; // 96 for better convergence

    Handle<QGModel> qgModel(ext::make_shared<QGModel>(qgParam, IrModel::Measure::BA, QGModel::Discretization::Euler,
                                                      true, tStepSize, 1e-6));

    {
        BOOST_TEST_MESSAGE("   compare P(0,T) market versus model...");

        constexpr double tol = 1E-4;

        Real T = 0.0;
        Real T1 = 10.0;
        Real ht = 0.001;
        while (T < T1 + tol) {
            BOOST_CHECK_CLOSE(curve->discount(T), qgModel->discountBond(0, T, Array(qgModel->n() + qgModel->n_aux(), 0.0)),
                              tol);
            T += ht;
        }
    }

    {
        BOOST_TEST_MESSAGE("   check E_t( P(t,T) / N(t)) = P(0,T) and E_t( 1 / N(t)) = P(0,t)");

        auto qgProcess = qgModel->stateProcess();

        Size seed = 23;
        Time t = 5.0;
        Time T = 10.0;
        Size steps = static_cast<Size>(t * nStepsPerYear);
        TimeGrid grid(t, steps);

        auto pgQg = makeMultiPathGenerator(SequenceType::SobolBrownianBridge, qgProcess, grid, seed);

        accumulator_set<double, stats<tag::mean, tag::error_of<tag::mean>>> s1, s2, s3, s4;

        Array x(qgModel->n() + qgModel->n_aux());

        for (Size i = 0; i < n; ++i) {

            auto p = pgQg->next().value;

            for (Size k = 0; k < x.size(); ++k) {
                x[k] = p[k].back();
            }

            s1(qgModel->discountBond(t, T, x) / qgModel->numeraireRatio(t, x));
            s2(1.0 / qgModel->numeraireRatio(t, x));
        }

        BOOST_TEST_MESSAGE("     market   : " << curve->discount(T));
        BOOST_TEST_MESSAGE("     model    : " << mean(s1) << " +- " << error_of<tag::mean>(s1));
        BOOST_TEST_MESSAGE("     market2  : " << curve->discount(t));
        BOOST_TEST_MESSAGE("     model2   : " << mean(s2) << " +- " << error_of<tag::mean>(s2));

        BOOST_CHECK_SMALL(std::abs(mean(s1) - curve->discount(T)), error_of<tag::mean>(s1));
        BOOST_CHECK_SMALL(std::abs(mean(s2) - curve->discount(t)), error_of<tag::mean>(s2));
    }

    {

        std::vector<Real> strike;
        std::vector<Real> qgivol;
        std::vector<Real> qgmcivol;

        for (Size trade = 0; trade < testData.swaption.size(); ++trade) {

            BOOST_TEST_MESSAGE("   check one-step mc swaption pricing against simulated swaption value, trade #"
                               << trade);

            auto& swaption = testData.swaption[trade];

            // qg analyical pricing
            auto analyticMcEngine = ext::make_shared<AnalyticQGSwaptionEngine>(qgModel, n, curve);
            swaption->setPricingEngine(analyticMcEngine);
            Real analyticQgNpv = swaption->NPV();
            Real analyticQgIvol =
                swaption->impliedVolatility(analyticQgNpv, curve, 0.0050, 1e-5, 100, 1e-7, 0.02, Normal);


            // extract swaption data for mc pricing below
            Real effectiveFixedRate = testData.underlying[trade]->fixedRate();
            Real multiplier = swaption->type() == Swap::Type::Payer ? 1.0 : -1.0;
            Real T0 = curve->timeFromReference(testData.fixedSchedule[0]);
            std::vector<Real> fixedPaymentTimes, fixedAccrualFractions;
            for (auto const& c : testData.underlying[trade]->fixedLeg()) {
                if (auto cpn = ext::dynamic_pointer_cast<Coupon>(c)) {
                    fixedPaymentTimes.push_back(curve->timeFromReference(c->date()));
                    fixedAccrualFractions.push_back(cpn->accrualPeriod());
                }
            }
            Size N = fixedPaymentTimes.size();

            auto qgProcess = qgModel->stateProcess();

            Size seed = 23;
            Time t = curve->timeFromReference(testData.exerciseDates.front());
            Size steps = static_cast<Size>(t * 96.0);
            TimeGrid grid(t, steps);

            auto pgQg = makeMultiPathGenerator(SequenceType::SobolBrownianBridge, qgProcess, grid, seed);

            accumulator_set<double, stats<tag::mean, tag::error_of<tag::mean>>> s1, s2;

            Array x(qgModel->n() + qgModel->n_aux());

            for (Size i = 0; i < n; ++i) {

                {
                    // qg mc pricing

                    auto p = pgQg->next().value;

                    for (Size k = 0; k < x.size(); ++k) {
                        x[k] = p[k].back();
                    }

                    Real A = 0.0;
                    for (Size k = 0; k < N; ++k) {
                        A += fixedAccrualFractions[k] * qgModel->discountBond(T0, fixedPaymentTimes[k], x, curve);
                    }

                    Real S = (1.0 - qgModel->discountBond(T0, fixedPaymentTimes[N - 1], x, curve)) / A;

                    s1(std::max(0.0, A * multiplier * (S - effectiveFixedRate) / qgModel->numeraireRatio(t, x, curve)));
                }

            }

            Real mcQgNpv = mean(s1);
            Real mcQgErr = error_of<tag::mean>(s1);
            Real mcQgIvol = swaption->impliedVolatility(mcQgNpv, curve, 0.0050, 1e-5, 100, 1e-7, 0.02, Normal);

            BOOST_TEST_MESSAGE("     strike        : " << effectiveFixedRate);
            BOOST_TEST_MESSAGE("     analytic qg npv  : " << analyticQgNpv);
            BOOST_TEST_MESSAGE("              qg ivol : " << analyticQgIvol);
            BOOST_TEST_MESSAGE("     mc       qg npv  : " << mcQgNpv << " +- " << mcQgErr);
            BOOST_TEST_MESSAGE("              qg ivol : " << mcQgIvol);

            strike.push_back(effectiveFixedRate);
            qgivol.push_back(analyticQgIvol);
            qgmcivol.push_back(mcQgIvol);

            // check analytic vs. mc qg npv

            BOOST_CHECK_SMALL(std::abs(analyticQgNpv - mcQgNpv), mcQgErr);

        }

        BOOST_TEST_MESSAGE("strike,qgivol,qgmcivol");
        for (Size i = 0; i < strike.size(); ++i) {
            BOOST_TEST_MESSAGE(strike[i] << "," << qgivol[i] << "," << qgmcivol[i]);
        }
    }
}



BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE_END()
