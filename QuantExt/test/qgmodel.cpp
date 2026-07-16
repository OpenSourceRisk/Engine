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
#include <qle/models/modelimpliedyieldtermstructure.hpp>
#include <qle/models/qgconstantparametrization.hpp>
#include <qle/models/qgmodel.hpp>
#include <qle/pricingengines/analytichwswaptionengine.hpp>
#include <qle/pricingengines/analyticlgmswaptionengine.hpp>
#include <qle/pricingengines/numericlgmmultilegoptionengine.hpp>

#include <ql/currencies/america.hpp>
#include <ql/exercise.hpp>
#include <ql/indexes/ibor/sofr.hpp>
#include <ql/indexes/ibor/usdlibor.hpp>
#include <ql/instruments/swaption.hpp>
#include <ql/pricingengines/swap/discountingswapengine.hpp>
#include <ql/termstructures/yield/flatforward.hpp>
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

BOOST_AUTO_TEST_CASE(test1fQqZeroBondPricingConstantParameters) {

    BOOST_TEST_MESSAGE("testing 1f QG zero bond pricing with constant parametrization...");

    Handle<YieldTermStructure> curve(ext::make_shared<FlatForward>(0, NullCalendar(), 0.02, Actual365Fixed()));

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
        auto hwParam = ext::make_shared<IrHwConstantParametrization>(USDCurrency(), curve, sigma, kappa);

        QGModel qgModel(qgParam, IrModel::Measure::BA, QGModel::Discretization::Euler, true, 0.04, 1e-6);
        HwModel hwModel(hwParam, IrModel::Measure::BA, HwModel::Discretization::Euler, true);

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

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE_END()
