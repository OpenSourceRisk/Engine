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
#include <ql/math/matrixutilities/expm.hpp>

namespace QuantExt {

AnalyticMcQGSwaptionEngine::AnalyticMcQGSwaptionEngine(const Handle<QGModel>& model,
                                                       const Handle<YieldTermStructure>& discountCurve)
    : GenericEngine<Swaption::arguments, Swaption::results>(), model_(model), p_(model->parametrization()),
      c_(discountCurve.empty() ? p_->termStructure() : discountCurve) {
    registerWith(model_);
    registerWith(c_);
}

double AnalyticMcQGSwaptionEngine::time(const QuantLib::Date& d) const {
    return p_->termStructure()->timeFromReference(d);
}

void AnalyticMcQGSwaptionEngine::calculate() const {

    // 1 determine a few indices, this is very similar to what we do in AnalyticLgmSwaptionEngine

    Date reference = p_->termStructure()->referenceDate();
    Date expiry = arguments_.exercise->dates().back();

    if (expiry <= reference) {
        // swaption is expired, possibly generated swap is not
        // valued by this engine, so we set the npv to zero
        results_.value = 0.0;
        return;
    }

    // Option::Type type = arguments_.type == VanillaSwap::Payer ? Option::Call : Option::Put;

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

    // 3 calculate the t0 fixed leg annuity

    Real annuity = 0.0;
    for (Size j = j1; j < fixedLeg.size(); ++j) {
        annuity += fixedLeg[j]->accrualPeriod() * c_->discount(fixedLeg[j]->date());
    }

    annuity *= arguments_.swap->nominal();

    // 3 calculate the flat (single-curve, no float spread) and actual float lev npv

    // Real floatLegNpv = 0.0;
    // Real flatFloatLegNpv = 0.0;

    // for (Size k = k1; k < floatingLeg.size(); ++k) {
    //     Real tmp = flatAmount(floatingLeg[k], c_);
    //     flatFloatLegNpv += tmp * c_->discount(floatingLeg[k]->date());
    //     floatLegNpv += floatingLeg[k]->amount() * c_->discount(floatingLeg[k]->date());
    // }

    // 4 calculate an effective t0 fixed rate corrected by the actual / flat float leg npv

    // Real fixedLegNpv = 0.0;
    // for (Size j = j1; j < fixedLeg.size(); ++j) {
    //     fixedLegNpv += fixedLeg[j]->amount() * c_->discount(fixedLeg[j]->date());
    // }

    // Real effectiveFixedRate = (fixedLegNpv - (floatLegNpv - flatFloatLegNpv)) / annuity;

    // 5 calculate the effective fair swap rate

    // Real effectiveFairSwapRate = flatFloatLegNpv / annuity;

    // 6 calculate the approximate swaption npv as in Piterbarg, 12.3.4.2

    // 6.1 calculate J_{k^T} and J_{k^T}^{-1} on a grid 0, .., T = T_0

    Real T0 = fixedAccrualTimes.front();

    Matrix J(p_->n() + 1, p_->n() + 1, 0.0);
    for (Size i = 0; i < p_->n() + 1; ++i)
        J(i, i) = 1.0;
    Matrix Jinv = J;

    std::vector<Matrix> JkTinv{J};
    std::vector<Real> Jtimes{0.0};

    Real sgn = 1.0;
    auto jode_fct = [&T0, &sgn, this](const Real t) {
        auto K = 2.0 * transpose(p_->sigma(t)) * p_->sigma(t) * model_->C(t, T0);
        auto kappa = p_->kappa(t);
        for (Size i = 0; i < K.rows(); ++i)
            K(i, i) += kappa[i];
        return sgn * K;
    };

    Real t0 = 0.0, t1;
    do {

        t1 = std::min(T0, t0 + model_->tStepSize());

        sgn = -1.0;
        J = QuantLib::Expm(jode_fct, t0, t1, J, model_->odeEps(), model_->odeH1(), model_->odeHmin());
        sgn = 1.0;
        Jinv = QuantLib::Expm_t(jode_fct, t0, t1, Jinv, model_->odeEps(), model_->odeH1(), model_->odeHmin());

        JkTinv.push_back(Jinv);
        Jtimes.push_back(t1);

        t0 = t1;

    } while (t1 < T0 && !close_enough(t1, T0));

    // 6.2 calculate mT0 = m^{T0}(0, T0, 0), nuT0 = nu^{T0}(0, T0, 0)

    Array mT0(p_->n() + 1, 0.0);
    Matrix nuT0(p_->n() + 1, p_->n() + 1, 0.0);

    for (Size i = 0; i < Jtimes.size(); ++i) {
        Real t = 0.5 * (Jtimes[i] + Jtimes[i + 1]);
        Real dt = Jtimes[i + 1] - Jtimes[i];
        auto j1 = 0.5 * (JkTinv[i + 1] + JkTinv[i]);
        auto j1sts = j1 * transpose(p_->sigma(t)) * p_->sigma(t);
        mT0 += j1sts * model_->B(t, T0) * dt;
        nuT0 += j1sts * transpose(j1) * dt;
    }

    mT0 = J * mT0;
    nuT0 = J * nuT0;

    // 6.3 calculate mT, nuT for T=T_1, ..., T_N using 1.39

    std::vector<Array> mT(fixedPaymentTimes.size());
    std::vector<Matrix> nuT(fixedPaymentTimes.size());

    for (Size i = 0; i < fixedPaymentTimes.size(); ++i) {
        std::tie(mT[i], nuT[i]) = calculateTForwardMoments(T0, fixedPaymentTimes[i], mT0, nuT0);
    }

    // 6.4 calculate the weights w_i, 1.38

    std::vector<Real> w(fixedPaymentTimes.size());
    for (Size i = 0; i < fixedPaymentTimes.size(); ++i) {
        w[i] = fixedAccrualFractions[i] * c_->discount(fixedPaymentTimes[i]) / annuity;
    }

    // 6.5 MC integration of swaption payoff over density 1.37

    results_.value = 0.0;
}

std::pair<Array, Matrix> AnalyticMcQGSwaptionEngine::calculateTForwardMoments(const Real T0, const Real T,
                                                                              const Array& mT0,
                                                                              const Matrix& nuT0) const {
    // Piterbarg, 12.A.3
    Matrix I(nuT0.rows(), nuT0.columns());
    for (Size i = 0; i < I.rows(); ++i)
        I(i, i) = 1.0;
    Matrix Q = -model_->C(T0, T);
    Array u = -model_->B(T0, T);
    return std::make_pair(mT0 - nuT0 * inverse(I + 2.0 * Q) * (2.0 * Q * mT0 + u), nuT0 * (I + 2 * Q * nuT0));
}

} // namespace QuantExt
