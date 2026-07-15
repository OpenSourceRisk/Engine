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

BOOST_FIXTURE_TEST_SUITE(QuantExtTestSuite, qle::test::TopLevelFixture)

BOOST_AUTO_TEST_SUITE(QGnfTest)

BOOST_AUTO_TEST_CASE(test1fConstantParametrization) {

    BOOST_TEST_MESSAGE("testing 1d QG constant parametrization...");

    Handle<YieldTermStructure> curve(ext::make_shared<FlatForward>(0, NullCalendar(), 0.02, Actual365Fixed()));

    Matrix sigma{{0.0050}};
    Array kappa{0.03};
    Real sigma1{0.0050}; // stochvol state
    Real kappa1{0.0};    // stochvol reversion
    Real eta{0.0};       // zero volvol
    Real omega{0.0};     // zero correlation rate / vol

    auto qgParam =
        ext::make_shared<IrQGConstantParametrization>(USDCurrency(), curve, sigma, kappa, sigma1, kappa1, eta, omega);

    QGModel qgModel(qgParam, IrModel::Measure::BA, QGModel::Discretization::Euler, true, 0.04, 1e-6);

    constexpr double tol = 1E-4;
    constexpr double tol2 = 1E-32;

    {
        BOOST_TEST_MESSAGE("testing P(0,T) market versus model...");

        Real T = 0.0;
        Real T1 = 10.0;
        Real ht = 0.001;
        while (T < T1 + tol) {
            BOOST_CHECK_CLOSE(curve->discount(T), qgModel.discountBond(0, T, Array(2, 0.0)), tol);
            T += ht;
        }
    }

    {
        BOOST_TEST_MESSAGE("check that C and B[1] is zero for zero volvol...");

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

    // debug output: a, A, B, C

    // {
    //     Real T = 0.0;
    //     Real T1 = 10.0;
    //     Real ht = 0.25;

    //     while (T < T1) {
    //         Real t = 0.0;
    //         while (t <= T) {
    //             BOOST_TEST_MESSAGE(t << "," << T << "," << qgModel.B(t, T)[0]);
    //             t += ht;
    //         }
    //         BOOST_TEST_MESSAGE("");
    //         T += ht;
    //     }
    // }

    // auto qgProcess = qgModel.stateProcess();

    // auto hwParam = ext::make_shared<IrHwConstantParametrization>(USDCurrency(), curve, sigma, kappa);
    // HwModel hwModel(hwParam);
    // auto hwProcess = hwModel.stateProcess();

    // Size n = 10;
    // Size seed = 121;
    // Time T = 5.0;
    // Size steps = static_cast<Size>(T * 24.0);
    // TimeGrid grid(T, steps);

    // auto pgQg = makeMultiPathGenerator(SequenceType::SobolBrownianBridge, qgProcess, grid, seed);
    // auto pgHw = makeMultiPathGenerator(SequenceType::SobolBrownianBridge, hwProcess, grid, seed);

    // for(Size i = 0; i< n; ++i) {
    //     auto p = pgQg->next().value;
    //     auto q = pgHw->next().value;
    //     for(Size j=0;j<grid.size();++j) {
    //         std::cout << i << "," << j << "," << grid[j] << "," << p[0][j] << "," << p[1][j] << "," << p[2][j] << ","
    //         << q[0][j] << "," << q[1][j] << std::endl;
    //     }
    // }
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE_END()
