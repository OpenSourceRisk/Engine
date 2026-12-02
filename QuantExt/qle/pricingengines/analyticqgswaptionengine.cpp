/*
 Copyright (C) 2026 AcadiaSoft, Inc.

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

#include <qle/pricingengines/analyticlgmswaptionengine.hpp>
#include <qle/pricingengines/analyticqgswaptionengine.hpp>

#include <ql/exercise.hpp>
#include <ql/math/matrixutilities/choleskydecomposition.hpp>
#include <ql/math/matrixutilities/expm.hpp>
#include <ql/math/randomnumbers/sobolrsg.hpp>

#include <boost/accumulators/accumulators.hpp>
#include <boost/accumulators/statistics/error_of_mean.hpp>
#include <boost/accumulators/statistics/mean.hpp>
#include <boost/accumulators/statistics/stats.hpp>

using namespace boost::accumulators;

namespace QuantExt {

AnalyticQGSwaptionEngine::AnalyticQGSwaptionEngine(const Handle<QGModel>& model, const Size mcSamples,
                                                   const Handle<YieldTermStructure>& discountCurve)
    : GenericEngine<Swaption::arguments, Swaption::results>(), model_(model), mcSamples_(mcSamples),
      p_(model->parametrization()), c_(discountCurve.empty() ? p_->termStructure() : discountCurve) {
    registerWith(model_);
    registerWith(c_);
}

double AnalyticQGSwaptionEngine::time(const QuantLib::Date& d) const {
    return p_->termStructure()->timeFromReference(d);
}

void AnalyticQGSwaptionEngine::calculate() const {

    const Size n = p_->n();

    // 1 determine a few indices, this is very similar to what we do in AnalyticLgmSwaptionEngine

    Date reference = p_->termStructure()->referenceDate();
    Date expiry = arguments_.exercise->dates().back();

    Real texp = time(expiry);

    if (expiry <= reference) {
        // swaption is expired, possibly generated swap is not
        // valued by this engine, so we set the npv to zero
        results_.value = 0.0;
        return;
    }

    Real multiplier = arguments_.type == VanillaSwap::Payer ? 1.0 : -1.0;

    QL_REQUIRE(arguments_.swap != nullptr,
               "AnalyticalLgmSwaptionEngine::calculate(): internal error, expected swap to be set.");
    const Schedule& fixedSchedule = arguments_.swap->fixedSchedule();
    const Schedule& floatSchedule = arguments_.swap->floatingSchedule();

    std::vector<QuantLib::ext::shared_ptr<FixedRateCoupon>> fixedLeg;
    std::vector<QuantLib::ext::shared_ptr<FloatingRateCoupon>> floatingLeg;

    for (auto const& c : arguments_.swap->fixedLeg()) {
        fixedLeg.push_back(QuantLib::ext::dynamic_pointer_cast<FixedRateCoupon>(c));
        QL_REQUIRE(fixedLeg.back(),
                   "AnalyticalLgmSwaptionEngine::calculate(): internal error, could not cast to FixedRateCoupon");
    }

    for (auto const& c : arguments_.swap->floatingLeg()) {
        floatingLeg.push_back(QuantLib::ext::dynamic_pointer_cast<FloatingRateCoupon>(c));
        QL_REQUIRE(
            floatingLeg.back(),
            "AnalyticalLgmSwaptionEngine::calculate(): internal error, could not cast to FloatingRateRateCoupon");
    }

    Size j1 = std::lower_bound(fixedSchedule.dates().begin(), fixedSchedule.dates().end(), expiry) -
              fixedSchedule.dates().begin();

    QL_REQUIRE(j1 < fixedLeg.size(), "fixed leg's periods are all before expiry.");

    Size k1 = std::lower_bound(floatSchedule.dates().begin(), floatSchedule.dates().end(), expiry) -
              floatSchedule.dates().begin();

    QL_REQUIRE(k1 < floatingLeg.size(), "floating leg's periods are all before expiry.");

    // 2 populate some members that are used below

    std::vector<Real> fixedAccrualTimes;
    std::vector<Real> fixedAccrualFractions;
    std::vector<Real> fixedPaymentTimes;

    fixedAccrualTimes.push_back(time(fixedLeg[j1]->accrualStartDate()));

    for (Size j = j1; j < fixedLeg.size(); ++j) {
        fixedAccrualTimes.push_back(time(fixedLeg[j]->accrualEndDate()));
        fixedAccrualFractions.push_back(fixedLeg[j]->accrualPeriod());
        fixedPaymentTimes.push_back(time(fixedLeg[j]->date()));
    }

    const Size N = fixedPaymentTimes.size();

    // 3 calculate today's fixed leg annuity

    Real annuity = 0.0;
    for (Size j = j1; j < fixedLeg.size(); ++j) {
        annuity += fixedLeg[j]->accrualPeriod() * c_->discount(fixedLeg[j]->date());
    }

    annuity *= arguments_.swap->nominal();

    // 4 calculate the flat (single-curve, no float spread) and actual float lev npv

    Real floatLegNpv = 0.0;
    Real flatFloatLegNpv = 0.0;

    for (Size k = k1; k < floatingLeg.size(); ++k) {
        Real tmp = flatAmount(floatingLeg[k], c_);
        flatFloatLegNpv += tmp * c_->discount(floatingLeg[k]->date());
        floatLegNpv += floatingLeg[k]->amount() * c_->discount(floatingLeg[k]->date());
    }

    // 5 calculate an effective, today's fixed rate corrected by the actual / flat float leg npv

    Real fixedLegNpv = 0.0;
    for (Size j = j1; j < fixedLeg.size(); ++j) {
        fixedLegNpv += fixedLeg[j]->amount() * c_->discount(fixedLeg[j]->date());
    }

    QL_REQUIRE(!QuantLib::close_enough(annuity, 0.0), "AnalyticQGSwaptionEngine: fixed-leg annuity must be non-zero");
    Real effectiveFixedRate = (fixedLegNpv - (floatLegNpv - flatFloatLegNpv)) / annuity;

    // 6 calculate the approximate swaption npv as in Piterbarg, 12.3.4.2

    // 6.1 calculate J_{k^T} and J_{k^T}^{-1} on a grid 0, .., texp = option expiry time

    Real T0 = fixedAccrualTimes.front();

    Matrix J(n + 1, n + 1, 0.0);
    for (Size i = 0; i < n + 1; ++i)
        J(i, i) = 1.0;
    Matrix Jinv = J;

    std::vector<Matrix> JkTinv{J};
    std::vector<Real> Jtimes{0.0};

    Real sgn = 1.0; // state for lambda that determines the sign of the result
    auto jode_fct = [&T0, &sgn, this](const Real t) {
        auto K = -2.0 * transpose(p_->sigma(t)) * p_->sigma(t) * model_->C(t, T0);
        auto kappa = p_->kappa(t);
        for (Size i = 0; i < K.rows(); ++i)
            K(i, i) += kappa[i];
        return sgn * K;
    };

    Real t0 = 0.0, t1;
    do {

        t1 = std::min(T0, t0 + model_->tStepSize());

        sgn = -1.0;
        J = QuantLib::Expm(jode_fct, t0, t1, J, model_->odeEps(), model_->odeH1(), model_->odeHMin());
        sgn = 1.0;
        Jinv = QuantLib::Expm_t(jode_fct, t0, t1, Jinv, model_->odeEps(), model_->odeH1(), model_->odeHMin());

        JkTinv.push_back(Jinv);
        Jtimes.push_back(t1);

        t0 = t1;

    } while (t1 < texp && !close_enough(t1, texp));

    // 6.2 calculate mT0 = m^{T0}(0, T0, 0), nuT0 = nu^{T0}(0, T0, 0)

    Array mT0(n + 1, 0.0);
    Matrix nuT0(n + 1, n + 1, 0.0);

    for (Size i = 0; i < Jtimes.size() - 1; ++i) {
        Real t = 0.5 * (Jtimes[i] + Jtimes[i + 1]);
        Real dt = Jtimes[i + 1] - Jtimes[i];
        auto j1 = 0.5 * (JkTinv[i + 1] + JkTinv[i]);
        auto j1sts = j1 * transpose(p_->sigma(t)) * p_->sigma(t);
        mT0 += j1sts * model_->B(t, T0) * dt;
        nuT0 += j1sts * transpose(j1) * dt;
    }

    mT0 = J * mT0;
    nuT0 = J * nuT0 * transpose(J);

    // 6.3 calculate mT, nuT for T=T_1, ..., T_N using 1.39

    std::vector<Array> mT(N);
    std::vector<Matrix> nuT(N);

    for (Size i = 0; i < N; ++i) {
        std::tie(mT[i], nuT[i]) = calculateTForwardMoments(T0, fixedPaymentTimes[i], mT0, nuT0);
    }

    // 6.4 calculate the accumulated weights aw_i = \sum_k=0^i w_k, see 1.38 for w_k

    std::vector<Real> aw(N);
    Real tmp = 0.0;
    for (Size i = 0; i < N; ++i) {
        tmp += fixedAccrualFractions[i] * c_->discount(fixedPaymentTimes[i]) / annuity;
        aw[i] = tmp;
    }
    aw.back() = 1.0; // overwrite with exact value

    // 6.5 MC integration of swaption payoff over density 1.37

    QuantLib::SobolRsg rsg(n + 2, 42, SobolRsg::DirectionIntegers::JoeKuoD7);

    InverseCumulativeNormal icn;

    Array nrv(n + 1), x0;

    std::vector<Matrix> sqrtCov;
    for (Size i = 0; i < N; ++i) {
        sqrtCov.push_back(QuantLib::CholeskyDecomposition(nuT[i], true));
    }

    boost::accumulators::accumulator_set<double, stats<tag::mean, tag::error_of<tag::mean>>> acc;

    for (Size sample = 0; sample < mcSamples_; ++sample) {

        const auto& rv = rsg.nextSequence().value;

        // determine the component i = 0, ..., N - 1 of mixed Gaussian to draw from

        Size i = std::min<Size>(N - 1, std::distance(aw.begin(), std::lower_bound(aw.begin(), aw.end(), rv[n + 1])));

        // draw a sample from the ith Gaussian with mean, variance = mT[i], nuT[i]

        for (Size j = 0; j < n + 1; ++j) {
            nrv[j] = icn(rv[j]);
        }

        x0 = sqrtCov[i] * nrv + mT[i];

        // price swaption conditional on x(T0) = x0

        Real A = 0.0;
        for (Size k = 0; k < N; ++k) {
            A += fixedAccrualFractions[k] * model_->discountBond(T0, fixedPaymentTimes[k], x0, c_);
        }
        Real S = (1.0 - model_->discountBond(T0, fixedPaymentTimes[N - 1], x0, c_)) / A;

        acc(std::max(0.0, multiplier * (S - effectiveFixedRate)));
    }

    results_.value = annuity * mean(acc);
    results_.errorEstimate = annuity * error_of<tag::mean>(acc);
}

std::pair<Array, Matrix> AnalyticQGSwaptionEngine::calculateTForwardMoments(const Real T0, const Real T,
                                                                            const Array& mT0,
                                                                            const Matrix& nuT0) const {
    // Piterbarg, 12.A.3
    Matrix I(nuT0.rows(), nuT0.columns(), 0.0);
    for (Size i = 0; i < I.rows(); ++i)
        I(i, i) = 1.0;
    Matrix Q = -model_->C(T0, T);
    Array u = -model_->B(T0, T);
    return std::make_pair(mT0 - nuT0 * inverse(I + 2.0 * Q * nuT0) * (2.0 * Q * mT0 + u),
                          nuT0 * inverse(I + 2 * Q * nuT0));
}

} // namespace QuantExt
