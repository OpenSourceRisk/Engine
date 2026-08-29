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

#include <qle/methods/multipathvariategenerator.hpp>
#include <qle/models/crossassetmodel.hpp>
#include <qle/pricingengines/genericmcirfxoptionengine.hpp>

namespace QuantExt {

GenericMcIrFxOptionEngine::GenericMcIrFxOptionEngine(ext::shared_ptr<IrModel> r, ext::shared_ptr<IrModel> q,
                                                     ext::shared_ptr<FxModel> fx, Matrix correlation, Size mcSamples,
                                                     Size timeStepsPerYear)
    : r_(std::move(r)), q_(std::move(q)), fx_(std::move(fx)), correlation_(std::move(correlation)),
      mcSamples_(mcSamples), timeStepsPerYear_(timeStepsPerYear) {

    registerWith(r_);
    registerWith(q_);
    registerWith(fx_);

    p_r_ = r_->parametrizationBase();
    p_q_ = q_->parametrizationBase();
    p_fx_ = fx_->parametrizationBase();

    model_ = ext::make_shared<CrossAssetModel>(std::vector<ext::shared_ptr<Parametrization>>{p_r_, p_q_, p_fx_},
                                               correlation_, SalvagingAlgorithm::Type::Spectral, IrModel::Measure::BA,
                                               CrossAssetModel::Discretization::BestMarginalDiscretization);
    process_ = model_->stateProcess();
}

void GenericMcIrFxOptionEngine::setMinObsTimeCutoff(Real t) {
    QL_REQUIRE(startValue_.empty(),
               "GenericMcIrFxOptionEngine::setMinObsTimeCutoff() must not be called after first calculation.");
    minObsTimeCutoff_ = t;
}

void GenericMcIrFxOptionEngine::setCachedExpiries(std::set<Date> expiries) const {
    expiries_ = std::move(expiries);
    resetCache();
}

void GenericMcIrFxOptionEngine::update() { resetCache(); }

void GenericMcIrFxOptionEngine::resetCache() const { cacheDirty_ = true; }

Real GenericMcIrFxOptionEngine::time(const Date& d) const {
    return model_->irModel(0)->termStructure()->timeFromReference(d);
}

void GenericMcIrFxOptionEngine::calculateStartValue() const {

    startValue_.resize(model_->dimension());

    for (Size i = 0; i < model_->dimension(); ++i)
        startValue_[i] = RandomVariable(mcSamples_, process_->initialValues()[i]);

    if (QuantLib::close_enough(minObsTimeCutoff_, 0.0))
        return;

    TimeGrid timeGrid(minObsTimeCutoff_,
                      static_cast<Size>(0.5 + minObsTimeCutoff_ * static_cast<Real>(timeStepsPerYear_)));

    auto varGen =
        makeMultiPathVariateGenerator(SequenceType::SobolBrownianBridge, model_->brownians(), timeGrid.size() - 1, 42);

    process_->resetCache(timeGrid.size() - 1);

    Array state(model_->dimension());

    for (Size p = 0; p < mcSamples_; ++p) {
        auto var = varGen->next().value;
        state = process_->initialValues();
        for (Size k = 0; k < timeGrid.size() - 1; ++k) {
            Real t0 = timeGrid[k];
            Real t1 = timeGrid[k + 1];
            state = process_->evolve(t0, state, t1 - t0, var[k]);
        }
        for (Size m = 0; m < model_->dimension(); ++m)
            startValue_[m].set(p, state[m]);
    }
}

void GenericMcIrFxOptionEngine::populatePaths() const {

    if (startValue_.empty())
        calculateStartValue();

    fxRate_.resize(expiries_.size(), RandomVariable(mcSamples_));
    numeraire_.resize(expiries_.size(), RandomVariable(mcSamples_));

    if (expiries_.empty())
        return;

    std::vector<Real> requiredTimes{minObsTimeCutoff_};
    std::for_each(expiries_.begin(), expiries_.end(), [&requiredTimes, this](const Date& d) {
        Real t = time(d);
        QL_REQUIRE(t > minObsTimeCutoff_, "GenericmcIrFxOptionEngine::populatePaths(): minObsTimeCutoff = "
                                              << minObsTimeCutoff_ << " >= expiry time " << t);
        requiredTimes.push_back(t);
    });

    TimeGrid timeGrid(requiredTimes.begin(), requiredTimes.end(),
                      static_cast<Size>(0.5 + requiredTimes.back() * static_cast<Real>(timeStepsPerYear_)));

    std::vector<Size> expiryIndices;
    std::for_each(expiries_.begin(), expiries_.end(), [&expiryIndices, &timeGrid, this](const Date& d) {
        expiryIndices.push_back(timeGrid.index(time(d)));
    });

    Size startIndex = timeGrid.index(minObsTimeCutoff_);

    auto varGen = makeMultiPathVariateGenerator(SequenceType::SobolBrownianBridge, model_->brownians(),
                                                timeGrid.size() - startIndex - 1, 42);

    process_->resetCache(timeGrid.size() - startIndex - 1);

    Size nIrState = model_->stateVariables(CrossAssetModel::AssetType::IR, 0);
    Array irState(nIrState);
    Array state(model_->dimension());

    Size fxStateIndex = model_->pIdx(CrossAssetModel::AssetType::FX, 0);

    for (Size p = 0; p < mcSamples_; ++p) {

        for (Size m = 0; m < model_->dimension(); ++m)
            state[m] = startValue_[m][p];

        auto var = varGen->next().value;

        Size counter = 0;
        for (Size k = startIndex; k < timeGrid.size(); ++k) {
            Real t0 = timeGrid[k];
            if (k == expiryIndices[counter]) {
                fxRate_[counter].set(p, std::exp(state[fxStateIndex]));
                for (Size j = 0; j < nIrState; ++j) {
                    irState[j] = state[j];
                }
                numeraire_[counter].set(p, model_->numeraire(0, t0, irState));
                counter++;
            }
            if (k < timeGrid.size() - 1) {
                Real t1 = timeGrid[k + 1];
                state = process_->evolve(t0, state, t1 - t0, var[k - startIndex]);
            }
        }
    }
}

void GenericMcIrFxOptionEngine::calculate() const {

    Date expiry = arguments_.exercise->lastDate();

    auto it = expiries_.find(expiry);
    if (it == expiries_.end()) {
        expiries_ = {expiry};
        cacheDirty_ = true;
        it = expiries_.begin();
    }

    if (cacheDirty_) {
        populatePaths();
        cacheDirty_ = false;
    }

    Size idx = static_cast<Size>(std::distance(expiries_.begin(), expiries_.find(expiry)));

    auto payoff = ext::dynamic_pointer_cast<StrikedTypePayoff>(arguments_.payoff);
    QL_REQUIRE(payoff, "GenericMcIrFxOptionEngine::calculate(): payoff does not derive from StrikedTypePayoff");

    Real strike = payoff->strike();
    Real omega = payoff->optionType() == Option::Type::Call ? 1.0 : -1.0;

    results_.value = expectation(max(omega * (fxRate_[idx] - strike) / numeraire_[idx], 0.0)).at(0);
}

} // namespace QuantExt
