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

#include <qle/methods/multipathgeneratorbase.hpp>
#include <qle/models/crossassetmodel.hpp>
#include <qle/pricingengines/genericmcirfxoptionengine.hpp>

namespace QuantExt {

GenericMcIrFxOptionEngine::GenericMcIrFxOptionEngine(ext::shared_ptr<Parametrization> r,
                                                     ext::shared_ptr<Parametrization> q,
                                                     ext::shared_ptr<Parametrization> fx, Matrix correlation,
                                                     Size mcSamples, Size timeStepsPerYear)
    : r_(std::move(r)), q_(std::move(q)), fx_(std::move(fx)), correlation_(std::move(correlation)),
      mcSamples_(mcSamples), timeStepsPerYear_(timeStepsPerYear) {}

void GenericMcIrFxOptionEngine::setCachedExpiries(std::set<Date> expiries) const {
    expiries_ = std::move(expiries);
    resetCache();
}

void GenericMcIrFxOptionEngine::resetCache() const { cacheDirty_ = true; }

Real GenericMcIrFxOptionEngine::time(const Date& d) const {
    return model_->irModel(0)->termStructure()->timeFromReference(d);
}

void GenericMcIrFxOptionEngine::populatePaths() const {

    if (expiries_.empty())
        return;

    fxRate_.resize(expiries_.size(), RandomVariable(mcSamples_));
    numeraire_.resize(expiries_.size(), RandomVariable(mcSamples_));

    model_ = ext::make_shared<CrossAssetModel>(std::vector<ext::shared_ptr<Parametrization>>{r_, q_, fx_}, correlation_,
                                               SalvagingAlgorithm::Type::Spectral, IrModel::Measure::BA,
                                               CrossAssetModel::Discretization::BestMarginalDiscretization);
    auto process = model_->stateProcess();

    std::vector<Real> requiredTimes;
    std::for_each(expiries_.begin(), expiries_.end(),
                  [&requiredTimes, this](const Date& d) { requiredTimes.push_back(time(d)); });

    TimeGrid timeGrid(requiredTimes.begin(), requiredTimes.end(),
                      static_cast<Size>(0.5 + requiredTimes.back() * static_cast<Real>(timeStepsPerYear_)));

    std::vector<Size> expiryIndices;
    std::for_each(requiredTimes.begin(), requiredTimes.end(),
                  [&expiryIndices, &timeGrid](const Time t) { expiryIndices.push_back(timeGrid.index(t)); });

    auto pathGen = makeMultiPathGenerator(SequenceType::SobolBrownianBridge, process, timeGrid, 42);

    Size nExpiries = expiries_.size();
    Size nIrState = model_->stateVariables(CrossAssetModel::AssetType::IR, 0);
    Array irState(nIrState);

    Size fxStateIndex = model_->pIdx(CrossAssetModel::AssetType::FX, 0);

    for (Size p = 0; p < mcSamples_; ++p) {
        auto path = pathGen->next().value;
        for (Size i = 0; i < nExpiries; ++i) {
            fxRate_[i].set(p, std::exp(path[fxStateIndex][expiryIndices[i]]));
            for (Size j = 0; j < nIrState; ++j) {
                irState[j] = path[j][expiryIndices[i]];
            }
            numeraire_[i].set(p, model_->numeraire(0, timeGrid[expiryIndices[i]], irState));
        }
    }
}

void GenericMcIrFxOptionEngine::calculate() const {

    Date expiry = arguments_.exercise->lastDate();

    auto pidx = std::distance(expiries_.begin(), expiries_.find(expiry));
    if (pidx == expiries_.size()) {
        expiries_ = {expiry};
        cacheDirty_ = true;
    }

    if (cacheDirty_) {
        populatePaths();
        cacheDirty_ = false;
    }

    auto payoff = ext::dynamic_pointer_cast<StrikedTypePayoff>(arguments_.payoff);
    QL_REQUIRE(payoff, "GenericMcIrFxOptionEngine::calculate(): payoff does not derive from StrikedTypePayoff");

    Real strike = payoff->strike();
    Real omega = payoff->optionType() == Option::Type::Call ? 1.0 : -1.0;

    auto idx = std::distance(expiries_.begin(), expiries_.find(expiry));
    QL_REQUIRE(idx < expiries_.size(), "GenericMcIrFxOptionEngine::calculate(): no path stored for expiry date "
                                           << expiry
                                           << ", was setCachedExpiries() called with the correct set of dates?");

    results_.value = expectation(max(omega * (fxRate_[idx] - strike) / numeraire_[idx], 0.0)).at(0);
}

} // namespace QuantExt
