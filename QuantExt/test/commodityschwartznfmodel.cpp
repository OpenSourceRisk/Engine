/*
 Copyright (C) 2025 Quaternion Risk Management Ltd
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

#include "utilities.hpp"
#include "toplevelfixture.hpp"

#include <boost/test/unit_test.hpp>
#include <boost/make_shared.hpp>
#include <boost/test/data/test_case.hpp>

#include <ql/currencies/america.hpp>
#include <ql/math/interpolations/linearinterpolation.hpp>
#include <ql/math/optimization/levenbergmarquardt.hpp>
#include <ql/math/randomnumbers/rngtraits.hpp>
#include <ql/math/statistics/incrementalstatistics.hpp>
#include <ql/methods/montecarlo/multipathgenerator.hpp>
#include <ql/methods/montecarlo/pathgenerator.hpp>
#include <ql/quotes/simplequote.hpp>
#include <ql/termstructures/yield/flatforward.hpp>
#include <ql/time/calendars/target.hpp>
#include <ql/time/daycounters/actual360.hpp>
#include <ql/time/daycounters/actualactual.hpp>
#include <ql/time/daycounters/thirty360.hpp>

#include <ql/instruments/payoffs.hpp>
#include <ql/exercise.hpp>


#include <qle/methods/multipathgeneratorbase.hpp>
#include <qle/models/commodityschwartznfmodel.hpp>
#include <qle/models/commodityschwartznfconstantparametrization.hpp>
#include <qle/models/commodityschwartznfconstantparametrizationwithseasonality.hpp>
#include <qle/models/commodityschwartznfpiecewiseparametrization.hpp>
#include <qle/models/commodityschwartz2fandersenparametrization.hpp>
#include <qle/models/commodityschwartzmodel.hpp>
#include <qle/models/commodityschwartzconstantparametrization.hpp>
#include <qle/processes/commodityschwartznfstateprocess.hpp>

#include <qle/termstructures/pricecurve.hpp>

#include <qle/pricingengines/commodityschwartznffutureoptionengine.hpp>
#include <qle/pricingengines/commodityschwartzfutureoptionengine.hpp>


#include <fstream>
#include <iostream>

// fix for boost 1.64, see https://lists.boost.org/Archives/boost/2016/11/231756.php
#if BOOST_VERSION >= 106400
#include <boost/serialization/array_wrapper.hpp>
#endif
#include <boost/accumulators/accumulators.hpp>
#include <boost/accumulators/statistics/covariance.hpp>
#include <boost/accumulators/statistics/density.hpp>
#include <boost/accumulators/statistics/error_of_mean.hpp>
#include <boost/accumulators/statistics/mean.hpp>
#include <boost/accumulators/statistics/stats.hpp>
#include <boost/accumulators/statistics/variates/covariate.hpp>
#include <boost/make_shared.hpp>

using namespace QuantLib;
using namespace QuantExt;

using namespace boost::accumulators;
namespace bdata = boost::unit_test::data;

namespace {

template <typename T> void check_close(const T& a, const T& b, const double tol) {
    auto it1 = a.begin();
    auto it2 = b.begin();
    while (it1 != a.end()) {
        BOOST_CHECK_CLOSE(*it1, *it2, tol);
        it1++;
        it2++;
    }
}

std::vector<Period> periods = { 1*Days, 1*Years, 2*Years, 3*Years, 5*Years, 10*Years, 15*Years, 20*Years, 30*Years };
std::vector<Real> prices { 100, 101, 102, 103, 105, 110, 115, 120, 130 };

struct CommoditySchwartzNfModelTestData : public qle::test::TopLevelFixture {
    CommoditySchwartzNfModelTestData(bool driftFreeState = false)
    : ts(QuantLib::ext::make_shared<InterpolatedPriceCurve<Linear>>(periods, prices, ActualActual(ActualActual::ISDA), USDCurrency())) {
        referenceDate = Date(10, November, 2022);
        Settings::instance().evaluationDate() = referenceDate;        
 
        // Define constant parametrization
        kappa = {1.18575, 0.0189524, 0.0601251, 0.079152};
        sigma = {{0.0122469, 0, 0, 0}, {0, 0.0117401, 0, 0}, {0, 0, 0.0169604, 0}, {0, 0, 0, 0.0108227}};
        seasonality = {{0.1, 0.2, 0.3, 0.1}, {0.2, 0.3, 0.1, 0.2}, {0.3, 0.1, 0.2, 0.3}}; 
        seasonality1F = {0.1, 0.2, 0.3};

        Array times{1.0, 2.0, 3.0};

        Handle<Quote> fx(QuantLib::ext::make_shared<SimpleQuote>(1.0));
       
        cParametrization = QuantLib::ext::make_shared<CommoditySchwartzNfConstantParametrization>(USDCurrency(), "WTI", ts, fx, sigma, kappa, driftFreeState);
        csParametrization = QuantLib::ext::make_shared<CommoditySchwartzNfConstantParametrizationWithSeasonality>(USDCurrency(), "WTI", ts, fx, sigma, kappa, times,
                                                                                                                                    seasonality, driftFreeState);
        aParametrization = QuantLib::ext::make_shared<CommoditySchwartz2fAndersenParametrization>(USDCurrency(), "WTI", ts, fx, sigma[0][0], sigma[1][1], 0.5, kappa[0], times,
                                                                                                                                    seasonality1F, driftFreeState);
                                                                                                                               
        pwParametrization = QuantLib::ext::make_shared<CommoditySchwartzNfPiecewiseParametrization>(USDCurrency(), "WTI", ts, fx, times,
                                                             std::vector<Matrix>(times.size() + 1, sigma),
                                                             std::vector<Array>(times.size() + 1, kappa), driftFreeState);
        
        QL_REQUIRE(cParametrization != NULL, "CommoditySchwartzNfConstantParametrization has null pointer");
        QL_REQUIRE(cParametrization != NULL, "CommoditySchwartzNfConstantParametrizationWithSeasonality has null pointer");
        QL_REQUIRE(aParametrization != NULL, "CommoditySchwartz2fAndersenParametrization has null pointer");
        QL_REQUIRE(pwParametrization != NULL, "CommoditySchwartzNfPiecewiseParametrization has null pointer");

        cModel =
            QuantLib::ext::make_shared<CommoditySchwartzNfModel>(cParametrization, CommoditySchwartzNfModel::Discretization::Euler);
        csModel =
            QuantLib::ext::make_shared<CommoditySchwartzNfModel>(csParametrization, CommoditySchwartzNfModel::Discretization::Euler);
        aModel =
            QuantLib::ext::make_shared<CommoditySchwartzNfModel>(aParametrization, CommoditySchwartzNfModel::Discretization::Euler);
        pwModel =
            QuantLib::ext::make_shared<CommoditySchwartzNfModel>(pwParametrization, CommoditySchwartzNfModel::Discretization::Euler);
    }

    SavedSettings backup;
    
    Date referenceDate;
    Handle<QuantExt::PriceTermStructure> ts;
    Array kappa;
    Matrix sigma;
    std::vector<Array> seasonality;
    Array seasonality1F;
    QuantLib::ext::shared_ptr<CommoditySchwartzNfConstantParametrization> cParametrization;
    QuantLib::ext::shared_ptr<CommoditySchwartzNfModel> cModel;
    QuantLib::ext::shared_ptr<CommoditySchwartzNfConstantParametrizationWithSeasonality> csParametrization;
    QuantLib::ext::shared_ptr<CommoditySchwartzNfModel> csModel;
    QuantLib::ext::shared_ptr<CommoditySchwartz2fAndersenParametrization> aParametrization;
    QuantLib::ext::shared_ptr<CommoditySchwartzNfModel> aModel;
    QuantLib::ext::shared_ptr<CommoditySchwartzNfPiecewiseParametrization> pwParametrization;
    QuantLib::ext::shared_ptr<CommoditySchwartzNfModel> pwModel;
}; // CommoditySchwarzModelTestData

} // namespace

BOOST_FIXTURE_TEST_SUITE(QuantExtTestSuite, qle::test::TopLevelFixture)

BOOST_AUTO_TEST_SUITE(CommoditySchwartzNfModelTest)

BOOST_AUTO_TEST_CASE(testCommoditySchwartzNfPiecewiseVsConstantParametrization){
    
    BOOST_TEST_MESSAGE("testing commodity schwartz piecewise parametrization vs. constant parametrization ...");
    CommoditySchwartzNfModelTestData data;
    std::vector<double> checkTimes = {0.0, 0.5, 0.7, 1.0, 1.5, 2.0, 2.2, 2.5, 3.0, 3.5, 4.0, 10.0};

    double tol = 1E-10;

    for (auto const& t : checkTimes) {

        check_close(data.cParametrization->sigma_x(t), data.pwParametrization->sigma_x(t), tol);
        check_close(data.cParametrization->kappa(t), data.pwParametrization->kappa(t), tol);
        check_close(data.cParametrization->y(t), data.pwParametrization->y(t), tol);

        for (auto const& T : checkTimes) {
            if (T < t)
                continue;
            check_close(data.cParametrization->M(t, T), data.pwParametrization->M(t, T), tol);
        }
    }
}

std::vector<bool> driftFreeState{false, true};

BOOST_DATA_TEST_CASE(testCommoditySchwartzNfModelMartingaleProperty, bdata::make(driftFreeState),
                     driftFreeState) {
    BOOST_TEST_MESSAGE("Testing martingale property in the COM Schwartz model ...");

    CommoditySchwartzNfModelTestData data(driftFreeState);
    QuantLib::ext::shared_ptr<StochasticProcess> cProcess = data.cModel->stateProcess();
    QuantLib::ext::shared_ptr<StochasticProcess> csProcess = data.csModel->stateProcess();
    QuantLib::ext::shared_ptr<StochasticProcess> aProcess = data.csModel->stateProcess();
    QuantLib::ext::shared_ptr<StochasticProcess> pwProcess = data.pwModel->stateProcess();

    QL_REQUIRE(cProcess != NULL, "cProcess has null pointer!");
    QL_REQUIRE(csProcess != NULL, "cProcess has null pointer!");
    QL_REQUIRE(aProcess != NULL, "cProcess has null pointer!");
    QL_REQUIRE(pwProcess != NULL, "pwProcess has null pointer!");
    std::vector<Real> times = {0.0, 0.1, 0.5, 1.0, 2.0, 5.0, 7.0, 10.0, 20.0};
        
    Size n = 100000; // number of paths
    Size seed = 42; // rng seed
    Time t = 5.0;  // simulation horizon
    Time T = 20.0;  // forward price maturity
    Size steps = 5*50;

    TimeGrid grid(t, steps);
    LowDiscrepancy::rsg_type sg = LowDiscrepancy::make_sequence_generator(data.kappa.size()*steps, seed);
    MultiPathGenerator<LowDiscrepancy::rsg_type> cPg(cProcess, grid, sg, false);
    MultiPathGenerator<LowDiscrepancy::rsg_type> csPg(csProcess, grid, sg, false);
    MultiPathGenerator<LowDiscrepancy::rsg_type> aPg(aProcess, grid, sg, false);
    MultiPathGenerator<LowDiscrepancy::rsg_type> pwPg(pwProcess, grid, sg, false);

    accumulator_set<double, stats<tag::mean, tag::variance, tag::error_of<tag::mean>>> acc_c_price, acc_cs_price, acc_a_price, acc_pw_price;// acc_state, acc_state_season;

    Array cState(4);
    Array csState(4);
    Array aState(2); //Andersen is 2 factor
    Array pwState(4);
    for (Size j = 0; j < n; ++j) {
        Sample<MultiPath> cPath = cPg.next();
        Sample<MultiPath> csPath = csPg.next();
        Sample<MultiPath> aPath = aPg.next();
        Sample<MultiPath> pwPath = pwPg.next();
        Size l = cPath.value[0].length() - 1;
        
        cState[0] = cPath.value[0][l];
        cState[1] = cPath.value[1][l];
        cState[2] = cPath.value[2][l];
        cState[3] = cPath.value[3][l];
        
        csState[0] = csPath.value[0][l];
        csState[1] = csPath.value[1][l];
        csState[2] = csPath.value[2][l];
        csState[3] = csPath.value[3][l];
        
        aState[0] = aPath.value[0][l];
        aState[1] = aPath.value[1][l];

        pwState[0] = pwPath.value[0][l];
        pwState[1] = pwPath.value[1][l];
        pwState[2] = pwPath.value[2][l];
        pwState[3] = pwPath.value[3][l];

        Real cPrice = data.cModel->forwardPrice(t, T, cState);
        acc_c_price(cPrice);
        Real csPrice = data.csModel->forwardPrice(t, T, csState);
        acc_cs_price(csPrice);
        Real aPrice = data.aModel->forwardPrice(t, T, aState);
        acc_a_price(aPrice);
        Real pwPrice = data.pwModel->forwardPrice(t, T, pwState);
        acc_pw_price(pwPrice);
    }    

    // Martingale test for F(t,T)
    {
        BOOST_TEST_MESSAGE("Constant parametrization results:");
        Real found = mean(acc_c_price);
        Real expected = data.cParametrization->priceCurve()->price(T);
        Real error = error_of<tag::mean>(acc_c_price);
        
        BOOST_TEST_MESSAGE("Check that E[F(t,T)] = F(0,T)");
        BOOST_TEST_MESSAGE("Avg = " << found
                           << " +- " << error
                           << " vs expected " << expected);
        BOOST_TEST(fabs(found - expected) < error, "Martingale test failed for F(t,T) evolution, found " << found << ", expected " << expected);
    }

    // Martingale test for F(t,T)
    {
        BOOST_TEST_MESSAGE("Constant parametrization with seasonality results:");
        Real found = mean(acc_cs_price);
        Real expected = data.csParametrization->priceCurve()->price(T);
        Real error = error_of<tag::mean>(acc_cs_price);
        
        BOOST_TEST_MESSAGE("Check that E[F(t,T)] = F(0,T)");
        BOOST_TEST_MESSAGE("Avg = " << found
                           << " +- " << error
                           << " vs expected " << expected);
        BOOST_TEST(fabs(found - expected) < error, "Martingale test failed for F(t,T) evolution, found " << found << ", expected " << expected);
    }

    // Martingale test for F(t,T)
    {
        BOOST_TEST_MESSAGE("Andersen parametrization results:");
        Real found = mean(acc_a_price);
        Real expected = data.aParametrization->priceCurve()->price(T);
        Real error = error_of<tag::mean>(acc_a_price);
        
        BOOST_TEST_MESSAGE("Check that E[F(t,T)] = F(0,T)");
        BOOST_TEST_MESSAGE("Avg = " << found
                           << " +- " << error
                           << " vs expected " << expected);
        BOOST_TEST(fabs(found - expected) < error, "Martingale test failed for F(t,T) evolution, found " << found << ", expected " << expected);
    }

    // Martingale test for F(t,T)
    {
        BOOST_TEST_MESSAGE("Piecewise parametrization results:");
        Real found = mean(acc_pw_price);
        Real expected = data.pwParametrization->priceCurve()->price(T);
        Real error = error_of<tag::mean>(acc_pw_price);
        
        BOOST_TEST_MESSAGE("Check that E[F(t,T)] = F(0,T)");
        BOOST_TEST_MESSAGE("Avg = " << found
                           << " +- " << error
                           << " vs expected " << expected);
        BOOST_TEST(fabs(found - expected) < error, "Martingale test failed for F(t,T) evolution, found " << found << ", expected " << expected);
    }

} // testMartingaleProperty

BOOST_AUTO_TEST_CASE(testCommoditySchwartzNfFutureOptionPricinEngineConstantPiecewiseTest) {
    
    BOOST_TEST_MESSAGE("Testing commodity schwartz nf future option pricing engine with piecewise and constant parametrizations ...");

    CommoditySchwartzNfModelTestData data;
    
    Date optionMaturity = data.referenceDate + Period(1, Years);
    Real strike = 102.0;
    Option::Type optionType = Option::Call;

    QuantLib::ext::shared_ptr<StrikedTypePayoff> payoff =
        QuantLib::ext::make_shared<QuantLib::PlainVanillaPayoff>(optionType, strike);
    QuantLib::ext::shared_ptr<Exercise> exercise =
        QuantLib::ext::make_shared<EuropeanExercise>(optionMaturity);
    VanillaOption option(payoff, exercise);

    QuantLib::ext::shared_ptr<PricingEngine> cEngine =
        QuantLib::ext::make_shared<QuantExt::CommoditySchwartzNfFutureOptionEngine>(data.cModel);
    
    option.setPricingEngine(cEngine);
    Real npvC = option.NPV();

    QuantLib::ext::shared_ptr<PricingEngine> pwEngine =
        QuantLib::ext::make_shared<QuantExt::CommoditySchwartzNfFutureOptionEngine>(data.pwModel);

    option.setPricingEngine(pwEngine);
    Real npvPw = option.NPV();

    BOOST_TEST(npvC == npvPw, "Commodity Schwartz NF Future Option NPV with constant parametrization " << npvC
               << " differs from piecewise parametrization " << npvPw);
}

BOOST_AUTO_TEST_CASE(testCommoditySchwartzNfFutureOptionPricinEngine1fNfTest2) {
    
    BOOST_TEST_MESSAGE("Testing commodity schwartz nf future option pricing engine with 1f future option pricing engine...");

    Handle<QuantExt::PriceTermStructure> ts(QuantLib::ext::make_shared<InterpolatedPriceCurve<Linear>>(periods, 
                            prices, ActualActual(ActualActual::ISDA), USDCurrency()));
    Handle<Quote> fx(QuantLib::ext::make_shared<SimpleQuote>(1.0));
    
    Date referenceDate = Date(10, November, 2022);
    Settings::instance().evaluationDate() = referenceDate;
     
    // 1F model 
    Real kappa = 0.03;
    Real sigma = 0.01;
    auto constantParams1f = QuantLib::ext::make_shared<CommoditySchwartzConstantParametrization>(USDCurrency(), "WTI", ts, fx, sigma, kappa, 0.0, false);
    auto model1f = QuantLib::ext::make_shared<CommoditySchwartzModel>(constantParams1f, CommoditySchwartzModel::Discretization::Exact);
    
    //Multi factor model 
    Array kappaA = {0.03};
    Matrix sigmaM{{0.01}};    
    auto constantParamsNf = ext::make_shared<CommoditySchwartzNfConstantParametrization>(USDCurrency(), "WTI", ts, fx, sigmaM, kappaA);
    auto modelNf = QuantLib::ext::make_shared<CommoditySchwartzNfModel>(constantParamsNf, CommoditySchwartzNfModel::Discretization::Euler);
    
    //Andersen model 
    double sigmaShort = 0.01;
    double sigmaLong = 0.0;
    double correlation = 0.5;
    Array times = {1.0, 2.0, 3.0};
    Array seasonality1F = {0.0, 0.0, 0.0};
    auto andersenParams = ext::make_shared<CommoditySchwartz2fAndersenParametrization>(USDCurrency(), "WTI", ts, fx, sigmaShort, sigmaLong, correlation, kappa, 
                                                                                          times, seasonality1F, false);                                             
    auto andersenModel = QuantLib::ext::make_shared<CommoditySchwartzNfModel>(andersenParams, CommoditySchwartzNfModel::Discretization::Euler);
    
    // option data
    Date optionMaturity = referenceDate + Period(1, Years);
    //Date futureMaturity = optionMaturity; // prompt future
    Real strike = 102.0;
    Option::Type optionType = Option::Call;
    QuantLib::ext::shared_ptr<StrikedTypePayoff> payoff =
        QuantLib::ext::make_shared<QuantLib::PlainVanillaPayoff>(optionType, strike);
    QuantLib::ext::shared_ptr<Exercise> exercise =
        QuantLib::ext::make_shared<EuropeanExercise>(optionMaturity);
    VanillaOption option(payoff, exercise);
    
    //1F Future Option pricing
    QuantLib::ext::shared_ptr<PricingEngine> engine1f =
        QuantLib::ext::make_shared<QuantExt::CommoditySchwartzFutureOptionEngine>(model1f);
    option.setPricingEngine(engine1f);
    Real npv1f = option.NPV();
    BOOST_TEST_MESSAGE("1F Future Option NPV: " << npv1f);

    //NF Future Option pricing
    QuantLib::ext::shared_ptr<PricingEngine> engineNf =
    QuantLib::ext::make_shared<QuantExt::CommoditySchwartzNfFutureOptionEngine>(modelNf);
    option.setPricingEngine(engineNf);
    Real npvNf = option.NPV();
    BOOST_TEST_MESSAGE("NF Future Option NPV: " << npvNf);

    //Andersen Future Option pricing
    QuantLib::ext::shared_ptr<PricingEngine> engineAndersen =
    QuantLib::ext::make_shared<QuantExt::CommoditySchwartzNfFutureOptionEngine>(andersenModel);
    option.setPricingEngine(engineNf);
    Real npvAndersen = option.NPV();
    BOOST_TEST_MESSAGE("Andersen Future Option NPV: " << npvAndersen);  

    //Tests
    BOOST_TEST(npvNf == npv1f, "Commodity Schwartz NF Future Option NPV with constant parametrization " << npvNf
               << " differs from 1F Future Option NPV with constant parametrization " << npv1f);

    BOOST_TEST(npvAndersen == npv1f, "Commodity Schwartz NF Future Option NPV with Andersen parametrization " << npvNf
               << " differs from 1F Future Option NPV with constant parametrization " << npv1f);
}

BOOST_AUTO_TEST_CASE(testCommoditySchwartzNfPiecewiseConstructor) {

    BOOST_TEST_MESSAGE("testing commodity schwartz nf piecewise parametrization basics ...");

    // Define constant parametrization
    
    Array kappa = {1.18575, 0.0189524, 0.0601251, 0.079152};
    Matrix sigma{{0.0122469, 0, 0, 0}, {0, 0, 0.0117401, 0}, {0, 0, 0.0169604, 0}, {0, 0, 0, 0.0108227}};
    Handle<QuantExt::PriceTermStructure> ts(QuantLib::ext::make_shared<InterpolatedPriceCurve<Linear>>(periods, 
                            prices, ActualActual(ActualActual::ISDA), USDCurrency()));
    Handle<Quote> fx(QuantLib::ext::make_shared<SimpleQuote>(1.0));
       
    auto constantParams = ext::make_shared<CommoditySchwartzNfConstantParametrization>(USDCurrency(), "WTI", ts, fx, sigma, kappa);
      
    // Define piecewise constant parametrization
    Array times = {5.0};
    std::vector<Array> piecewiseKappa = {{1.18575, 0.0189524, 0.0601251, 0.079152},
                                         {1.181209, 0.52398, 0.0601251, 0.122529}};
    std::vector<Matrix> piecewiseSigma = {{{0.0122469, 0, 0, 0}, {0, 0, 0.0117401, 0}, {0, 0, 0.0169604, 0}, {0, 0, 0, 0.0108227}},
                                          {{0.0122469, 0, 0, 0}, {0, 0, 0.0117401, 0}, {0, 0, 0.0169604, 0}, {0, 0, 0, 0.0108227}}};

    auto piecewiseParams =
        ext::make_shared<CommoditySchwartzNfPiecewiseParametrization>(USDCurrency(), "WTI", ts, fx, times, piecewiseSigma, piecewiseKappa);

    // Test correct inner dimensions of parameters
    BOOST_TEST(constantParams->n() == piecewiseParams->n());
    BOOST_TEST(constantParams->m() == piecewiseParams->m());

    // Test piecewise constant is selecting correct params
    BOOST_TEST(piecewiseParams->kappa(2.5) == piecewiseKappa[0]);
    BOOST_TEST(piecewiseParams->kappa(5.0) == piecewiseKappa[1]);
    BOOST_TEST(piecewiseParams->kappa(8.4) == piecewiseKappa[1]);

    BOOST_TEST(piecewiseParams->sigma_x(0.0) == piecewiseSigma[0]);
    BOOST_TEST(piecewiseParams->sigma_x(25.93) == piecewiseSigma[1]);
}

BOOST_AUTO_TEST_CASE(testCommoditySchwartzNfConstantWithSeasonalityConstructor) {

    BOOST_TEST_MESSAGE("testing commodity schwartz nf constant parametrization with seasonality basics ...");
    // Define constant parametrization
    Array kappa = {0.1, 0.2};
    Matrix sigma = {{0.01, 0}, {0, 0.02}};
    std::vector<Array> seasonality = {{0.1, 0.1}, {0.2, 0.2}, {0.3, 0.3}};
    Array times{1.0, 2.0, 3.0};

    // Define constant parametrization
    Handle<QuantExt::PriceTermStructure> ts(QuantLib::ext::make_shared<InterpolatedPriceCurve<Linear>>(periods, 
                            prices, ActualActual(ActualActual::ISDA), USDCurrency()));
    Handle<Quote> fx(QuantLib::ext::make_shared<SimpleQuote>(1.0));
       
    auto csParams = ext::make_shared<CommoditySchwartzNfConstantParametrizationWithSeasonality>(USDCurrency(), "WTI", ts, fx, sigma, kappa, times, seasonality, false);
   
    Array kappaArray = csParams->kappa(0.0);
    Matrix sigmaMatrix = csParams->sigma_x(0.0);
    Array s0 = csParams->seasonality(0.0);
    Array s05 = csParams->seasonality(0.5);
    Array s1 = csParams->seasonality(1.0);
    Array s15 = csParams->seasonality(1.5);
    Array s2 = csParams->seasonality(2.0);
    Array s25 = csParams->seasonality(2.5);
    Array s3 = csParams->seasonality(3.0);
    Array s4 = csParams->seasonality(4.0);
    Real err =  1E-6;

    BOOST_TEST((kappaArray[0] - 0.1) < err);
    BOOST_TEST((kappaArray[1] - 0.2) < err);

    BOOST_TEST((sigmaMatrix[0][0] - 0.01) < err);
    BOOST_TEST((sigmaMatrix[0][1] - 0.0) < err);
    BOOST_TEST((sigmaMatrix[1][0] - 0.0) < err);
    BOOST_TEST((sigmaMatrix[1][1] - 0.02) < err);

    BOOST_TEST((s0[0] - exp(0.1)) < err);
    BOOST_TEST((s05[0] - exp(0.1)) < err);
    BOOST_TEST((s1[0] - exp(0.2)) < err);
    BOOST_TEST((s15[0] - exp(0.2)) < err);
    BOOST_TEST((s2[0] - exp(0.3)) < err);
    BOOST_TEST((s25[0] - exp(0.3)) < err);
    BOOST_TEST((s3[0] - exp(0.3)) < err);
    BOOST_TEST((s4[0] - exp(0.3)) < err);

    BOOST_TEST((s0[1] - exp(0.1)) < err);
    BOOST_TEST((s05[1] - exp(0.1)) < err);
    BOOST_TEST((s1[1] - exp(0.2)) < err);
    BOOST_TEST((s15[1] - exp(0.2)) < err);
    BOOST_TEST((s2[1] - exp(0.3)) < err);
    BOOST_TEST((s25[1] - exp(0.3)) < err);
    BOOST_TEST((s3[1] - exp(0.3)) < err);
    BOOST_TEST((s4[1] - exp(0.3)) < err);
}

BOOST_AUTO_TEST_CASE(testCommoditySchwartzNfAndersenConstructor) {

    BOOST_TEST_MESSAGE("testing commodity schwartz nf andersen parametrization basics ...");

    Real sigmaShort = 0.5;
    Real sigmaLong = 0.17;
    Real correlation = 0.5;
    Real meanReversion = 0.3;

    Array seasonality = {0.1, 0.2, 0.3};
    Array times = {1.0, 2.0, 3.0};

    // Define constant parametrization
    Handle<QuantExt::PriceTermStructure> ts(QuantLib::ext::make_shared<InterpolatedPriceCurve<Linear>>(periods, 
                            prices, ActualActual(ActualActual::ISDA), USDCurrency()));
    Handle<Quote> fx(QuantLib::ext::make_shared<SimpleQuote>(1.0));
       
    auto andersenParams = ext::make_shared<CommoditySchwartz2fAndersenParametrization>(USDCurrency(), "WTI", ts, fx, sigmaShort, sigmaLong, correlation, meanReversion, times, seasonality, false);
   

    Array kappaArray = andersenParams->kappa(0.0);
    Matrix sigmaMatrix = andersenParams->sigma_x(0.0);

    //Array times = {1.0, 2.0, 3.0};
    Array s0 = andersenParams->seasonality(0.0);
    Array s05 = andersenParams->seasonality(0.5);
    Array s1 = andersenParams->seasonality(1.0);
    Array s15 = andersenParams->seasonality(1.5);
    Array s2 = andersenParams->seasonality(2.0);
    Array s25 = andersenParams->seasonality(2.5);
    Array s3 = andersenParams->seasonality(3.0);
    Array s4 = andersenParams->seasonality(4.0);
    Real err =  1E-6;

    BOOST_TEST((kappaArray[0] - 0.3) < err);
    BOOST_TEST((kappaArray[1] - 0.0) < err);
    BOOST_TEST((sigmaMatrix[0][0] - 0.08) < err);
    BOOST_TEST((sigmaMatrix[0][1] - 0.17) < err);
    BOOST_TEST((sigmaMatrix[1][0] - 0.4330127) < err);
    BOOST_TEST((sigmaMatrix[1][1] - 0.0) < err);

    BOOST_TEST((s0[0] - exp(0.1)) < err);
    BOOST_TEST((s05[0] - exp(0.1)) < err);
    BOOST_TEST((s1[0] - exp(0.1)) < err);
    BOOST_TEST((s15[0] - exp(0.2)) < err);
    BOOST_TEST((s2[0] - exp(0.2)) < err);
    BOOST_TEST((s25[0] - exp(0.3)) < err);
    BOOST_TEST((s3[0] - exp(0.3)) < err);
    BOOST_TEST((s4[0] - exp(0.3)) < err);

    BOOST_TEST((s0[1] - exp(0.1)) < err);
    BOOST_TEST((s05[1] - exp(0.1)) < err);
    BOOST_TEST((s1[1] - exp(0.1)) < err);
    BOOST_TEST((s15[1] - exp(0.2)) < err);
    BOOST_TEST((s2[1] - exp(0.2)) < err);
    BOOST_TEST((s25[1] - exp(0.3)) < err);
    BOOST_TEST((s3[1] - exp(0.3)) < err);
    BOOST_TEST((s4[1] - exp(0.3)) < err);
}


BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE_END()
