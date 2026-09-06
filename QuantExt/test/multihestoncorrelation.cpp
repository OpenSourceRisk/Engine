/*
 Copyright (C) 2026 Quaternion Risk Management Ltd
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
#include <boost/test/unit_test.hpp>

#include <qle/methods/multipathgeneratorbase.hpp>
#include <qle/methods/multipathvariategenerator.hpp>
#include <qle/processes/multiassetquantohestonprocess.hpp>

#include <ql/math/matrixutilities/pseudosqrt.hpp>
#include <ql/processes/hestonprocess.hpp>
#include <ql/quotes/simplequote.hpp>
#include <ql/termstructures/yield/flatforward.hpp>
#include <ql/time/calendars/nullcalendar.hpp>
#include <ql/time/daycounters/actual365fixed.hpp>

#include <boost/accumulators/accumulators.hpp>
#include <boost/accumulators/statistics/covariance.hpp>
#include <boost/accumulators/statistics/error_of_mean.hpp>
#include <boost/accumulators/statistics/mean.hpp>
#include <boost/accumulators/statistics/stats.hpp>
#include <boost/accumulators/statistics/variates/covariate.hpp>

using namespace QuantLib;
using namespace QuantExt;
using namespace boost::unit_test_framework;
using namespace boost::accumulators;

BOOST_FIXTURE_TEST_SUITE(QuantExtTestSuite, qle::test::TopLevelFixture)
BOOST_AUTO_TEST_SUITE(MultiHestonCorrelationTest)

BOOST_AUTO_TEST_CASE(testCorrelation) {

    BOOST_TEST_MESSAGE("Testing spot correlation for 2 Heston processes in HestonProcess");

    std::vector<HestonProcess::Discretization> disc = {
        HestonProcess::Discretization::PartialTruncation,
        HestonProcess::Discretization::FullTruncation,
        HestonProcess::Discretization::Reflection,
        HestonProcess::Discretization::NonCentralChiSquareVariance,
        HestonProcess::Discretization::QuadraticExponential,
        HestonProcess::Discretization::QuadraticExponentialMartingale
        /*,
        HestonProcess::Discretization::BroadieKayaExactSchemeLobatto,
        HestonProcess::Discretization::BroadieKayaExactSchemeLaguerre,
        HestonProcess::Discretization::BroadieKayaExactSchemeTrapezoidal*/};

    Handle<YieldTermStructure> nullRate(ext::make_shared<FlatForward>(0, NullCalendar(), 0.0, Actual365Fixed()));
    Handle<Quote> s0(ext::make_shared<SimpleQuote>(1.0));

    accumulator_set<double, stats<tag::mean, tag::error_of<tag::mean>>> m1, m2;
    accumulator_set<double, stats<tag::covariance<double, tag::covariate1>>> v11, v12, v22;

    Real r = 0.5, rho1 = 0.9, rho2 = 0.5;

    Real tStep = 0.001;

    Matrix C = {
        {1.0, 0.0, r, 0.0},
        {0.0, 1.0, 0.0, 0.0},
        {r, 0.0, 1.0, 0.0},
        {0.0, 0.0, 0.0, 1.0},
    };

    Matrix sqrtC = pseudoSqrt(C, SalvagingAlgorithm::Spectral);

    BOOST_TEST_MESSAGE("C=\n" << C << "sqrtC=\n" << sqrtC);

    Matrix lowerCorr1 = {{1.0, 0.0}, {rho1, std::sqrt(1.0 - rho1 * rho1)}};
    Matrix lowerCorr2 = {{1.0, 0.0}, {rho2, std::sqrt(1.0 - rho2 * rho2)}};
    Matrix lowerDecorr1 = inverse(lowerCorr1);
    Matrix lowerDecorr2 = inverse(lowerCorr2);
    Matrix upperCorr1 = {{std::sqrt(1.0 - rho1 * rho1), rho1}, {0.0, 1.0}};
    Matrix upperCorr2 = {{std::sqrt(1.0 - rho2 * rho2), rho2}, {0.0, 1.0}};
    Matrix upperDecorr1 = inverse(upperCorr1);
    Matrix upperDecorr2 = inverse(upperCorr2);

    Matrix decorrCorr1 = upperDecorr1 * lowerCorr1;
    Matrix decorrCorr2 = upperDecorr2 * lowerCorr2;

    BOOST_TEST_MESSAGE("decorrCorr1                         = \n" << decorrCorr1);
    BOOST_TEST_MESSAGE("decorrCorr1 * transpose(decorrCorr1) = \n" << decorrCorr1 * transpose(decorrCorr1));
    BOOST_TEST_MESSAGE("decorrCorr2                         = \n" << decorrCorr2);
    BOOST_TEST_MESSAGE("decorrCorr2 * transpose(decorrCorr2) = \n" << decorrCorr2 * transpose(decorrCorr2));

    BOOST_TEST_MESSAGE("C=\n" << C << "sqrt(C)=\n" << sqrtC);

    for (auto const& d : disc) {

        HestonProcess p1(nullRate, nullRate, s0, 0.04, 1.0, 0.04, 0.5, rho1, d);
        HestonProcess p2(nullRate, nullRate, s0, 0.04, 1.0, 0.04, 0.5, rho2, d);

        auto pg = makeMultiPathVariateGenerator(SequenceType::SobolBrownianBridge, 4, 1, 42);

        Array h1 = p1.initialValues();
        Array h2 = p2.initialValues();

        for (Size i = 0; i < 1 << 17; ++i) {

            auto dw = pg->next().value.front();
            auto dz = sqrtC * dw;

            Array dz1 = Array{dz[0], dz[1]};
            Array dz2 = Array{dz[2], dz[3]};

            // for schemes 3,4,5 we need to correlate with lower and decorrelate with upper triangular matrix
            if (d == HestonProcess::Discretization::NonCentralChiSquareVariance ||
                d == HestonProcess::Discretization::QuadraticExponential ||
                d == HestonProcess::Discretization::QuadraticExponentialMartingale) {
                dz1 = decorrCorr1 * dz1;
                dz2 = decorrCorr2 * dz2;
            }

            Real x1 = std::log(p1.evolve(0.0, h1, tStep, dz1)[0]);
            Real x2 = std::log(p2.evolve(0.0, h2, tStep, dz2)[0]);

            m1(x1);
            m2(x2);
            v11(x1, covariate1 = x1);
            v22(x2, covariate1 = x2);
            v12(x1, covariate1 = x2);
        }

        Real corr = covariance(v12) / (std::sqrt(covariance(v11)) * std::sqrt(covariance(v22)));

        BOOST_TEST_MESSAGE("discretization " << static_cast<int>(d) << ": mean1 = " << mean(m1)
                                             << ", mean2 = " << mean(m2) << ", c12 = " << corr);

        BOOST_CHECK_CLOSE(corr, r, 0.1);
    }
}

BOOST_AUTO_TEST_CASE(testCorrelation2) {

    BOOST_TEST_MESSAGE("Testing spot correlation for 2 Heston processes in MultiAssetQuantoHestonProcess");

    std::vector<HestonProcess::Discretization> disc = {
        HestonProcess::Discretization::PartialTruncation,
        HestonProcess::Discretization::FullTruncation,
        HestonProcess::Discretization::Reflection,
        HestonProcess::Discretization::NonCentralChiSquareVariance,
        HestonProcess::Discretization::QuadraticExponential,
        HestonProcess::Discretization::QuadraticExponentialMartingale
        /*,
        HestonProcess::Discretization::BroadieKayaExactSchemeLobatto,
        HestonProcess::Discretization::BroadieKayaExactSchemeLaguerre,
        HestonProcess::Discretization::BroadieKayaExactSchemeTrapezoidal*/};

    Handle<YieldTermStructure> nullRate(ext::make_shared<FlatForward>(0, NullCalendar(), 0.0, Actual365Fixed()));
    Handle<Quote> s0(ext::make_shared<SimpleQuote>(1.0));

    accumulator_set<double, stats<tag::mean, tag::error_of<tag::mean>>> m1, m2;
    accumulator_set<double, stats<tag::covariance<double, tag::covariate1>>> v11, v12, v22;

    Matrix C = {{1.0, 0.5}, {0.5, 1.0}};

    BOOST_TEST_MESSAGE("C=\n" << C);

    for (auto const& d : disc) {

        auto p1 = ext::make_shared<HestonProcess>(nullRate, nullRate, s0, 0.04, 1.0, 0.04, 0.5, 0.9, d);
        auto p2 = ext::make_shared<HestonProcess>(nullRate, nullRate, s0, 0.04, 1.0, 0.04, 0.5, 0.5, d);

        auto p = ext::make_shared<MultiAssetQuantoHestonProcess>(std::vector<ext::shared_ptr<HestonProcess>>{p1, p2},
                                                                 std::vector<Size>{Null<Size>(), Null<Size>()}, C);

        TimeGrid timeGrid{0.0, 0.001};

        auto pg = makeMultiPathGenerator(SequenceType::SobolBrownianBridge, p, timeGrid, 42);

        for (Size i = 0; i < 1 << 17; ++i) {

            const auto& path = pg->next().value;

            Real x1 = std::log(path[0][1]);
            Real x2 = std::log(path[2][1]);

            m1(x1);
            m2(x2);
            v11(x1, covariate1 = x1);
            v22(x2, covariate1 = x2);
            v12(x1, covariate1 = x2);
        }

        Real corr = covariance(v12) / (std::sqrt(covariance(v11)) * std::sqrt(covariance(v22)));

        BOOST_TEST_MESSAGE("discretization " << static_cast<int>(d) << ": mean1 = " << mean(m1)
                                             << ", mean2 = " << mean(m2) << ", c12 = " << corr);

        BOOST_CHECK_CLOSE(corr, 0.5, 0.1);
    }
}

BOOST_AUTO_TEST_SUITE_END()
BOOST_AUTO_TEST_SUITE_END()
