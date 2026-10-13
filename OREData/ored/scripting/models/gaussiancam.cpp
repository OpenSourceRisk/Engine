/*
 Copyright (C) 2019 Quaternion Risk Management Ltd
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

#include <ored/utilities/currencyparser.hpp>
#include <ored/scripting/models/gaussiancam.hpp>
#include <qle/models/infdkvectorised.hpp>

#include <qle/math/randomvariablelsmbasissystem.hpp>
#include <qle/methods/multipathvariategenerator.hpp>
#include <qle/instruments/pathlevelresult.hpp>

#include <ored/utilities/indexparser.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/modelparsers.hpp>
#include <ored/utilities/to_string.hpp>

#include <ql/math/comparison.hpp>
#include <ql/quotes/simplequote.hpp>
#include <qle/cashflows/averageonindexedcoupon.hpp>
#include <qle/cashflows/averageonindexedcouponpricer.hpp>
#include <qle/cashflows/overnightindexedcoupon.hpp>
#include <qle/math/flatextrapolation.hpp>
#include <qle/models/crossassetmodel.hpp>
#include <qle/models/jyimpliedzeroinflationtermstructure.hpp>
#include <qle/models/lgmvectorised.hpp>
#include <qle/utilities/inflation.hpp>

namespace {

QuantExt::RandomVariable
sesonalizeCPIRandomVariable(const QuantLib::Date& observationDate, const QuantExt::RandomVariable& CPI,
                            const QuantLib::ext::shared_ptr<QuantLib::ZeroInflationTermStructure>& ts) {
    if (ts->seasonality() == nullptr) {
        return CPI;
    }
    auto seasonCurve = QuantLib::ext::dynamic_pointer_cast<QuantLib::MultiplicativePriceSeasonality>(ts->seasonality());
    QL_REQUIRE(seasonCurve != nullptr, "Seasonality curve is not of type MultiplicativePriceSeasonality");
    QuantExt::RandomVariable factor{CPI.size(), seasonCurve->seasonalityFactor(observationDate)};
    return CPI * factor;
}

} // namespace

namespace ore {
namespace data {

using namespace QuantLib;
using namespace QuantExt;

GaussianCam::GaussianCam(
    const Handle<CrossAssetModel>& cam, const Size paths, const std::vector<std::string>& currencies,
    const std::vector<Handle<YieldTermStructure>>& curves, const std::vector<Handle<Quote>>& fxSpots,
    const std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<InterestRateIndex>>>& irIndices,
    const std::vector<std::pair<std::string, QuantLib::ext::shared_ptr<ZeroInflationIndex>>>& infIndices,
    const std::vector<std::string>& indices, const std::vector<std::string>& indexCurrencies,
    const std::set<Date>& simulationDates, const QuantLib::ext::shared_ptr<IborFallbackConfig>& iborFallbackConfig,
    const std::vector<Size>& projectedStateProcessIndices,
    const std::vector<std::string>& conditionalExpectationModelStates, const Params& params,
    const Size timeStepsPerYear)
    : ModelImpl(Type::MC, params, curves.front()->dayCounter(), paths, currencies, irIndices, infIndices, indices,
                indexCurrencies, simulationDates, iborFallbackConfig),
      cam_(cam), curves_(curves), fxSpots_(fxSpots), timeStepsPerYear_(timeStepsPerYear),
      projectedStateProcessIndices_(projectedStateProcessIndices) {

    // check inputs

    QL_REQUIRE(!cam_.empty(), "model is empty");
    QL_REQUIRE(cam_->measure() == IrModel::Measure::LGM, "GaussianCam: measure LGM required.");

    // register with observables

    for (auto const& o : curves_)
        registerWith(o);
    for (auto const& o : fxSpots_)
        registerWith(o);

    registerWith(cam_);

    // set conditional expectation model states

    conditionalExpectationUseIr_ =
        conditionalExpectationModelStates.empty() ||
        std::find(conditionalExpectationModelStates.begin(), conditionalExpectationModelStates.end(), "IR") !=
            conditionalExpectationModelStates.end();
    conditionalExpectationUseInf_ =
        conditionalExpectationModelStates.empty() ||
        std::find(conditionalExpectationModelStates.begin(), conditionalExpectationModelStates.end(), "INF") !=
            conditionalExpectationModelStates.end();
    conditionalExpectationUseAsset_ =
        conditionalExpectationModelStates.empty() ||
        std::find(conditionalExpectationModelStates.begin(), conditionalExpectationModelStates.end(), "Asset") !=
            conditionalExpectationModelStates.end();

} // GaussianCam ctor

Size GaussianCam::size() const {
    if (injectedPathTimes_ == nullptr)
        if (inTrainingPhase_)
            return params_.trainingSamples;
        else
            return Model::size();
    else {
        return overwriteModelSize_;
    }
}

void GaussianCam::releaseMemory() {
    underlyingPaths_.clear();
    underlyingPathsTraining_.clear();
    irStates_.clear();
    logdqdp_.clear();
    infStates_.clear();
    irStatesTraining_.clear();
    logdqdpTraining_.clear();
    infStatesTraining_.clear();
    irIndexValueCache_.clear();
}

void GaussianCam::resetNPVMem() { storedRegressionModel_.clear(); }

const Date& GaussianCam::referenceDate() const {
    calculate();
    return referenceDate_;
}

void GaussianCam::performCalculations() const {

    QL_REQUIRE(!inTrainingPhase_, "GaussianCam::performCalculations(): state inTrainingPhase should be false, this was "
                                  "not resetted appropriately.");

    referenceDate_ = curves_.front()->referenceDate();

    // set up time grid

    effectiveSimulationDates_.clear();
    effectiveSimulationDates_.insert(referenceDate());
    for (auto const& d : simulationDates_) {
        if (d >= referenceDate())
            effectiveSimulationDates_.insert(d);
    }

    std::vector<Real> times;
    for (auto const& d : effectiveSimulationDates_) {
        times.push_back(timeFromReference(d));
    }

    Size steps = std::max(std::lround(timeStepsPerYear_ * times.back() + 0.5), 1l);
    timeGrid_ = TimeGrid(times.begin(), times.end(), steps);
    positionInTimeGrid_.resize(times.size());
    for (Size i = 0; i < positionInTimeGrid_.size(); ++i)
        positionInTimeGrid_[i] = timeGrid_.index(times[i]);

    // clear underlying paths

    underlyingPaths_.clear();
    underlyingPathsTraining_.clear();
    irStates_.clear();
    logdqdp_.clear();
    irStatesTraining_.clear();
    logdqdpTraining_.clear();
    infStates_.clear();
    infStatesTraining_.clear();

    // init underlying path where we map a date to a randomvariable representing the path values

    for (auto const& d : effectiveSimulationDates_) {
        underlyingPaths_[d] = std::vector<RandomVariable>(indices_.size(), RandomVariable(size(), 0.0));
        irStates_[d] = std::vector<RandomVariable>(currencies_.size(), RandomVariable(size(), 0.0));
        if(cam_->hasNonZeroMarketPriceOfRisk()) {
            logdqdp_[d] = RandomVariable(size(), 0.0);
        }
        infStates_[d] = std::vector<std::pair<RandomVariable, RandomVariable>>(
            infIndices_.size(), std::make_pair(RandomVariable(size(), 0.0), RandomVariable(size(), 0.0)));

        if (trainingSamples() != Null<Size>() && injectedPathTimes_ == nullptr) {
            underlyingPathsTraining_[d] =
                std::vector<RandomVariable>(indices_.size(), RandomVariable(trainingSamples(), 0.0));
            irStatesTraining_[d] =
                std::vector<RandomVariable>(currencies_.size(), RandomVariable(trainingSamples(), 0.0));
            if (cam_->hasNonZeroMarketPriceOfRisk()) {
                logdqdpTraining_[d] = RandomVariable(size(), 0.0);
            }
            infStatesTraining_[d] = std::vector<std::pair<RandomVariable, RandomVariable>>(
                infIndices_.size(),
                std::make_pair(RandomVariable(trainingSamples(), 0.0), RandomVariable(trainingSamples(), 0.0)));
        }
    }

    // populate index mappings

    currencyPositionInProcess_.clear();
    currencyPositionInCam_.clear();
    for (Size i = 0; i < currencies_.size(); ++i) {
        currencyPositionInProcess_.push_back(
            cam_->pIdx(CrossAssetModel::AssetType::IR, cam_->ccyIndex(parseCurrency(currencies_[i]))));
        currencyPositionInCam_.push_back(
            cam_->idx(CrossAssetModel::AssetType::IR, cam_->ccyIndex(parseCurrency(currencies_[i]))));
    }

    if (cam_->hasNonZeroMarketPriceOfRisk())
        logdqdpPositionInProcess_ = cam_->pIdxDqDp();

    irIndexPositionInCam_.clear();
    for (Size i = 0; i < irIndices_.size(); ++i) {
        irIndexPositionInCam_.push_back(cam_->ccyIndex(irIndices_[i].second->currency()));
    }

    infIndexPositionInProcess_.clear();
    infIndexPositionInCam_.clear();
    for (Size i = 0; i < infIndices_.size(); ++i) {
        Size infIdx = cam_->infIndex(infIndices_[i].first.infName());
        infIndexPositionInProcess_.push_back(cam_->pIdx(CrossAssetModel::AssetType::INF, infIdx));
        infIndexPositionInCam_.push_back(infIdx);
    }

    indexPositionInProcess_.clear();
    eqIndexInCam_.resize(indices_.size());
    comIndexInCam_.resize(indices_.size());
    std::fill(eqIndexInCam_.begin(), eqIndexInCam_.end(), Null<Size>());
    std::fill(comIndexInCam_.begin(), comIndexInCam_.end(), Null<Size>());
    for (Size i = 0; i < indices_.size(); ++i) {
        if (indices_[i].isFx()) {
            // FX
            Size ccyIdx = cam_->ccyIndex(parseCurrency(indexCurrencies_[i]));
            QL_REQUIRE(ccyIdx > 0, "fx index '" << indices_[i] << "' has unexpected for ccy = base ccy");
            indexPositionInProcess_.push_back(cam_->pIdx(CrossAssetModel::AssetType::FX, ccyIdx - 1));
        } else if (indices_[i].isEq()) {
            // EQ
            Size eqIdx = cam_->eqIndex(indices_[i].eq()->name());
            indexPositionInProcess_.push_back(cam_->pIdx(CrossAssetModel::AssetType::EQ, eqIdx));
            eqIndexInCam_[i] = eqIdx;
        } else if (indices_[i].isComm()) {
            // COM
            Size comIdx = cam_->comIndex(indices_[i].commName());
            indexPositionInProcess_.push_back(cam_->pIdx(CrossAssetModel::AssetType::COM, comIdx));
            comIndexInCam_[i] = comIdx;
        } else {
            QL_FAIL("GuassianCam::performCalculations(): index '" << indices_[i].name()
                                                                  << "' expected to be FX, EQ, COMM");
        }
    }

    // populate path values

    populatePathValues(size(), underlyingPaths_, irStates_, logdqdp_, infStates_, times, false);
    if (trainingSamples() != Null<Size>() && injectedPathTimes_ == nullptr) {
        populatePathValues(trainingSamples(), underlyingPathsTraining_, irStatesTraining_, logdqdpTraining_,
                           infStatesTraining_, times, true);
    }
}

void GaussianCam::populatePathValues(const Size nSamples, std::map<Date, std::vector<RandomVariable>>& paths,
                                     std::map<Date, std::vector<RandomVariable>>& irStates,
                                     std::map<Date, RandomVariable>& logdqdp,
                                     std::map<Date, std::vector<std::pair<RandomVariable, RandomVariable>>>& infStates,
                                     const std::vector<Real>& times, const bool isTraining) const {
    // get state process

    auto process = params_.marketPriceOfRiskMode == McRegressionModel::MarketPriceOfRiskMode::Unadjusted &&
                           cam_->hasNonZeroMarketPriceOfRisk()
                       ? ext::make_shared<CrossAssetStateProcess>(cam_.currentLink(), cam_->dayCounter(), true)
                       : cam_->stateProcess();

    // set reference date values, if there are no future simulation dates, we are done

    // FX, EQ, COMM indcies
    for (Size k = 0; k < indices_.size(); ++k) {
        paths[referenceDate_][k].setAll(std::exp(process->initialValues().at(indexPositionInProcess_[k])));
    }

    // IR states per currency (they are all just 0)
    for (Size k = 0; k < currencies_.size(); ++k) {
        irStates[referenceDate()][k].setAll(0.0);
    }

    // logdqdp
    if (cam_->hasNonZeroMarketPriceOfRisk()) {
        logdqdp[referenceDate()].setAll(0.0);
    }

    // INF DK or JY state, we happen to have two components (x,y) for each, so no case distinction needed
    for (Size k = 0; k < infIndices_.size(); ++k) {
        infStates[referenceDate()].push_back(
            std::make_pair(RandomVariable(nSamples, process->initialValues().at(infIndexPositionInProcess_[k])),
                           RandomVariable(nSamples, process->initialValues().at(infIndexPositionInProcess_[k] + 1))));
    }

    if (effectiveSimulationDates_.size() == 1)
        return;

    // populate path values

    if (process->size() == 1 && injectedPathTimes_ == nullptr && !cam_->hasNonZeroMarketPriceOfRisk()) {

        // we treat the case of a one dimensional process separately for optimisation reasons; we know that in
        // this case we have a single, driftless LGM process for currency 0

        auto lgmProcess = QuantLib::ext::dynamic_pointer_cast<StochasticProcess1D>(cam_->lgm(0)->stateProcess());

        std::vector<Real> stdDevs(times.size() - 1);
        for (Size i = 0; i < times.size() - 1; ++i) {
            stdDevs[i] = lgmProcess->stdDeviation(times[i], 0.0, times[i + 1] - times[i]);
        }

        // generate paths using own variate generator
        auto gen = makeMultiPathVariateGenerator(isTraining ? params_.trainingSequenceType : params_.sequenceType, 1,
                                                 times.size() - 1, isTraining ? params_.trainingSeed : params_.seed,
                                                 params_.sobolOrdering, params_.sobolDirectionIntegers);

        for (auto s = std::next(irStates.begin(), 1); s != irStates.end(); ++s)
            for (auto& r : s->second)
                r.expand();

        for (Size path = 0; path < nSamples; ++path) {
            auto p = gen->next();
            Real state = 0.0;
            auto date = effectiveSimulationDates_.begin();
            for (Size i = 0; i < times.size() - 1; ++i) {
                state += stdDevs[i] * p.value[i][0];
                ++date;
                irStates[*date][0].data()[path] = state;
            }
        }

    } else {

        // case process size > 1 or we have injected paths, we use the normal process interface to evolve the process

        QuantLib::ext::shared_ptr<MultiPathGeneratorBase> pathGen;

        // build a temporary repository of the state prcess values, since we want to access them not path by path
        // below - for efficiency reasons the loop over the paths should be the innermost loop there!

        std::vector<std::vector<std::vector<Real>>> pathValues(
            effectiveSimulationDates_.size() - 1,
            std::vector<std::vector<Real>>(process->size(), std::vector<Real>(nSamples)));

        if (injectedPathTimes_ == nullptr) {

            // the usual path generator

            if (auto tmp = QuantLib::ext::dynamic_pointer_cast<CrossAssetStateProcess>(process)) {
                tmp->resetCache(timeGrid_.size() - 1);
            }

            auto pathGen = makeMultiPathGenerator(isTraining ? params_.trainingSequenceType : params_.sequenceType,
                                                  process, timeGrid_, isTraining ? params_.trainingSeed : params_.seed,
                                                  params_.sobolOrdering, params_.sobolDirectionIntegers);
            for (Size i = 0; i < nSamples; ++i) {
                MultiPath path = pathGen->next().value;
                for (Size j = 0; j < effectiveSimulationDates_.size() - 1; ++j) {
                    for (Size k = 0; k < process->size(); ++k) {
                        pathValues[j][k][i] = path[k][positionInTimeGrid_[j + 1]];
                    }
                }
            }
        } else {

            // simple linear interpolation of injected paths, TODO explore the usage of Brownian Bridges here

            std::vector<Real> relevantPathTimes;
            std::vector<Size> relevantPathIndices;

            for (Size j = 0; j < injectedPathRelevantTimeIndexes_->size(); ++j) {
                size_t pathIdx = (*injectedPathRelevantPathIndexes_)[j];
                size_t timeIdx = (*injectedPathRelevantTimeIndexes_)[j];
                relevantPathTimes.push_back((*injectedPathTimes_)[timeIdx]);
                relevantPathIndices.push_back(pathIdx);
            }
            Array y(relevantPathTimes.size());
            auto pathInterpolator =
                LinearFlat().interpolate(relevantPathTimes.begin(), relevantPathTimes.end(), y.begin());
            pathInterpolator.enableExtrapolation();
            for (Size i = 0; i < nSamples; ++i) {
                for (Size k = 0; k < process->size(); ++k) {
                    for (Size j = 0; j < relevantPathTimes.size(); ++j) {
                        y[j] = (*injectedPaths_)[relevantPathIndices[j]][projectedStateProcessIndices_[k]][i];
                    }
                    pathInterpolator.update();
                    for (Size j = 0; j < times.size() - 1; ++j) {
                        pathValues[j][k][i] = pathInterpolator(times[j + 1]);
                    }
                }
            }
        }

        // FX, EQ, COMM indices
        std::vector<std::vector<RandomVariable*>> rvs(
            indices_.size(), std::vector<RandomVariable*>(effectiveSimulationDates_.size() - 1));
        auto date = effectiveSimulationDates_.begin();
        for (Size i = 0; i < effectiveSimulationDates_.size() - 1; ++i) {
            ++date;
            for (Size j = 0; j < indices_.size(); ++j) {
                rvs[j][i] = &paths[*date][j];
                rvs[j][i]->expand();
            }
        }
        for (Size k = 0; k < indices_.size(); ++k) {
            for (Size j = 1; j < effectiveSimulationDates_.size(); ++j) {
                for (Size i = 0; i < nSamples; ++i) {
                    rvs[k][j - 1]->data()[i] = std::exp(pathValues[j - 1][indexPositionInProcess_[k]][i]);
                }
            }
        }

        // IR states per currency
        std::vector<std::vector<RandomVariable*>> rvs2(
            currencies_.size(), std::vector<RandomVariable*>(effectiveSimulationDates_.size() - 1));
        auto date2 = effectiveSimulationDates_.begin();
        for (Size i = 0; i < effectiveSimulationDates_.size() - 1; ++i) {
            ++date2;
            for (Size j = 0; j < currencies_.size(); ++j) {
                rvs2[j][i] = &irStates[*date2][j];
                rvs2[j][i]->expand();
            }
        }
        for (Size k = 0; k < currencies_.size(); ++k) {
            for (Size j = 1; j < effectiveSimulationDates_.size(); ++j) {
                for (Size i = 0; i < nSamples; ++i) {
                    rvs2[k][j - 1]->data()[i] = pathValues[j - 1][currencyPositionInProcess_[k]][i];
                }
            }
        }

        // logdqdp
        if (cam_->hasNonZeroMarketPriceOfRisk()) {
            std::vector<RandomVariable*> rvs3(effectiveSimulationDates_.size() - 1);
            auto date2 = effectiveSimulationDates_.begin();
            for (Size i = 0; i < effectiveSimulationDates_.size() - 1; ++i) {
                ++date2;
                rvs3[i] = &logdqdp[*date2];
                rvs3[i]->expand();
            }
            for (Size j = 1; j < effectiveSimulationDates_.size(); ++j) {
                for (Size i = 0; i < nSamples; ++i) {
                    rvs3[j - 1]->data()[i] = pathValues[j - 1][logdqdpPositionInProcess_][i];
                }
            }
        }

        // INF states per index, again we do not need to distinguish DK and JY here
        std::vector<std::vector<RandomVariable*>> rvs3a(
            infIndices_.size(), std::vector<RandomVariable*>(effectiveSimulationDates_.size() - 1));
        std::vector<std::vector<RandomVariable*>> rvs3b(
            infIndices_.size(), std::vector<RandomVariable*>(effectiveSimulationDates_.size() - 1));
        auto date3 = effectiveSimulationDates_.begin();
        for (Size i = 0; i < effectiveSimulationDates_.size() - 1; ++i) {
            ++date3;
            for (Size j = 0; j < infIndices_.size(); ++j) {
                rvs3a[j][i] = &infStates[*date3][j].first;
                rvs3b[j][i] = &infStates[*date3][j].second;
                rvs3a[j][i]->expand();
                rvs3b[j][i]->expand();
            }
        }
        for (Size k = 0; k < infIndices_.size(); ++k) {
            for (Size j = 1; j < effectiveSimulationDates_.size(); ++j) {
                for (Size i = 0; i < nSamples; ++i) {
                    rvs3a[k][j - 1]->data()[i] = pathValues[j - 1][infIndexPositionInProcess_[k]][i];
                    rvs3b[k][j - 1]->data()[i] = pathValues[j - 1][infIndexPositionInProcess_[k] + 1][i];
                }
            }
        }
    }
}

RandomVariable GaussianCam::getIndexValue(const Size indexNo, const Date& d, const Date& fwd) const {
    auto res = underlyingPaths_.at(d).at(indexNo);
    if (comIndexInCam_[indexNo] != Null<Size>()) {
        // handle com (TODO: performace optimization via vectorized version of com model)
        RandomVariable tmp(res.size());
        for (Size i = 0; i < tmp.size(); ++i) {
            tmp.set(i, cam_->comModel(comIndexInCam_[indexNo])
                           ->forwardPrice(timeFromReference(d), timeFromReference(fwd != Null<Date>() ? fwd : d),
                                          Array(1, std::log(res[i]))));
        }
        return tmp;
    } else if (fwd != Null<Date>()) {
        // handle fx, eq -> incorporate forwarding factor if applicable
        auto ccy = std::find(currencies_.begin(), currencies_.end(), indexCurrencies_[indexNo]);
        QL_REQUIRE(ccy != currencies_.end(), "GaussianCam::getIndexValue(): can not get currency for index #"
                                                 << indexNo << "(" << indices_.at(indexNo) << ")");
        if (indices_[indexNo].isFx()) {
            res *= getDiscount(std::distance(currencies_.begin(), ccy), d, fwd) / getDiscount(0, d, fwd);
        } else if (eqIndexInCam_[indexNo] != Null<Size>()) {
            // the CAM assumes a deterministic dividend curve for EQ
            auto div = cam_->eqbs(eqIndexInCam_[indexNo])->equityDivYieldCurveToday();
            res *= RandomVariable(size(), div->discount(fwd) / div->discount(d)) /
                   getDiscount(std::distance(currencies_.begin(), ccy), d, fwd,
                               cam_->eqbs(eqIndexInCam_[indexNo])->equityIrCurveToday());
        } else if (comIndexInCam_[indexNo] != Null<Size>()) {

        } else {
            QL_FAIL("GaussianGam::getIndexValue(): did not recognise  index #" << indexNo << "("
                                                                               << indices_.at(indexNo));
        }
    }
    return res;
}

RandomVariable GaussianCam::getIrIndexValue(const Size indexNo, const Date& d, const Date& fwd) const {
    Date fixingDate = d;
    if (fwd != Null<Date>())
        fixingDate = fwd;
    // ensure a valid fixing date
    fixingDate = irIndices_[indexNo].second->fixingCalendar().adjust(fixingDate);
    // look up required fixing in cache and return it if found
    if (auto cacheValue = irIndexValueCache_.find(std::make_tuple(indexNo, d, fixingDate));
        cacheValue != irIndexValueCache_.end()) {
        return cacheValue->second;
    }
    // compute value, add to cache and return it
    Size currencyIdx = irIndexPositionInCam_[indexNo];
    LgmVectorised lgmv(cam_->irlgm1f(currencyIdx));
    auto result =
        lgmv.fixing(irIndices_[indexNo].second, fixingDate, timeFromReference(d), irStates_.at(d).at(currencyIdx));
    irIndexValueCache_[std::make_tuple(indexNo, d, fixingDate)] = result;
    return result;
}

RandomVariable GaussianCam::getInfIndexValue(const Size indexNo, const Date& d, const Date& fwd) const {
    Date fixingDate = d;
    Date obsDate = d;
    if (fwd != Null<Date>())
        fixingDate = fwd;
    const auto& index = infIndices_[indexNo].second;
    const auto zits = index->zeroInflationTermStructure().currentLink();
    auto lag = simulationLag(zits);
    // we have an simulation lag when simulating inf indices, we need to adjust the observation date accordingly,
    // (see scriptedtrade.cpp, when compiling the inflation simulation dates).
    auto laggedObsDate = obsDate + lag;
    auto laggedFixingDate = fixingDate + lag;
    auto const& state = infStates_.at(laggedObsDate).at(indexNo);
    Size camIndex = infIndexPositionInCam_[indexNo];
    // Calculate time from curve base date to observation and fixing date and not from reference date, as
    // inflation curves are starting from their base date < reference date, and we have to add the time from base
    // date to reference date to the timeFromReference calculation
    auto modelDc = cam_->dayCounter().value_or(zits->dayCounter());
    Real t = modelDc.yearFraction(zits->referenceDate(), laggedObsDate);
    Real T = modelDc.yearFraction(zits->referenceDate(), laggedFixingDate);
    RandomVariable result(size());
    if (cam_->modelType(CrossAssetModel::AssetType::INF, camIndex) == CrossAssetModel::ModelType::DK) {
        Real baseFixing = infIndices_[indexNo].second->fixing(zits->baseDate());
        baseFixing = deseasonalizeCPI(zits->baseDate(), baseFixing, zits);
        InfDkVectorised infdkv(*cam_);
        RandomVariable baseFixingVec(size(), baseFixing);
        QL_REQUIRE(t < T || close_enough(t, T), "infdkI: t (" << t << ") <= T (" << T << ") required");
        auto dk = infdkv.infdkI(camIndex, t, T, state.first, state.second);
        result = baseFixingVec * dk.first * (fixingDate != obsDate ? dk.second : RandomVariable(size(), 1.0));
    } else if (cam_->modelType(CrossAssetModel::AssetType::INF, camIndex) == CrossAssetModel::ModelType::JY) {
        result = exp(state.second);
        if (fixingDate != obsDate) {
            // we need a forward cpi, TODO vectorise this computation
            RandomVariable growthFactor(size());
            growthFactor.expand();
            for (Size p = 0; p < size(); ++p) {
                growthFactor.data()[p] = inflationGrowth(*cam_, indexNo, t, T, state.first[p], state.second[p]);
            }
            result *= growthFactor;
        }
    } else {
        QL_FAIL("GaussianCam::getInfIndexValue(): unknown model type for inflation index "
                << infIndices_[indexNo].first.name());
    }
    return sesonalizeCPIRandomVariable(obsDate, result, zits);
}

RandomVariable GaussianCam::fwdCompAvg(const bool isAvg, const std::string& indexInput, const Date& obsdate,
                                       const Date& start, const Date& end, const Real spread, const Real gearing,
                                       const Integer lookback, const Natural rateCutoff, const Natural fixingDays,
                                       const bool includeSpread, const Real cap, const Real floor,
                                       const bool nakedOption, const bool localCapFloor) const {
    calculate();
    auto ir = std::find_if(irIndices_.begin(), irIndices_.end(),
                           [&indexInput](const std::pair<IndexInfo, QuantLib::ext::shared_ptr<InterestRateIndex>>& p) {
                               return p.first.name() == indexInput;
                           });
    QL_REQUIRE(ir != irIndices_.end(),
               "GaussianCam::fwdCompAvg() ir index " << indexInput << " not found, this is unexpected");
    Size irIndexPos = irIndexPositionInCam_[std::distance(irIndices_.begin(), ir)];
    LgmVectorised lgmv(cam_->lgm(irIndexPos)->parametrization());
    auto on = QuantLib::ext::dynamic_pointer_cast<OvernightIndex>(ir->second);
    QL_REQUIRE(on, "GaussianCam::fwdCompAvg(): expected on index for " << indexInput);
    // only used to extract fixing and value dates
    auto coupon = QuantLib::ext::make_shared<QuantExt::OvernightIndexedCoupon>(
        end, 1.0, start, end, on, gearing, spread, Date(), Date(), DayCounter(), false, includeSpread, lookback * Days,
        rateCutoff, fixingDays);
    // get model time and state
    Date effobsdate = std::max(referenceDate(), obsdate);
    const auto& modelState = irStates_.at(effobsdate)[irIndexPos];
    const auto& modelTime = timeFromReference(effobsdate);
    if (isAvg) {
        return lgmv.averagedOnRate(on, coupon->fixingDates(), coupon->valueDates(), coupon->dt(), rateCutoff,
                                   includeSpread, spread, gearing, lookback * Days, cap, floor, localCapFloor,
                                   nakedOption, modelTime, modelState);
    } else {
        return lgmv.compoundedOnRate(on, coupon->fixingDates(), coupon->valueDates(), coupon->dt(), rateCutoff,
                                     includeSpread, spread, gearing, lookback * Days, cap, floor, localCapFloor,
                                     nakedOption, modelTime, modelState);
    }
}

RandomVariable GaussianCam::getDiscount(const Size idx, const Date& s, const Date& t) const {
    return getDiscount(idx, s, t, Handle<YieldTermStructure>());
}

RandomVariable GaussianCam::getDiscount(const Size idx, const Date& s, const Date& t,
                                        const Handle<YieldTermStructure>& targetCurve) const {
    LgmVectorised lgmv(cam_->lgm(currencyPositionInCam_[idx])->parametrization());
    Handle<YieldTermStructure> effectiveTargetCurve;
    if (!targetCurve.empty()) {
        effectiveTargetCurve = targetCurve;
    } else {
        effectiveTargetCurve = curves_[idx];
    }
    return lgmv.discountBond(timeFromReference(s), curves_.front()->timeFromReference(t), irStates_.at(s)[idx],
                             effectiveTargetCurve);
}

RandomVariable GaussianCam::getNumeraire(const Date& s) const {
    LgmVectorised lgmv(cam_->lgm(currencyPositionInCam_[0])->parametrization());
    auto tmp = lgmv.numeraireRatio(timeFromReference(s), irStates_.at(s)[0], {}, curves_.front());
    if (cam_->hasNonZeroMarketPriceOfRisk() &&
        params_.marketPriceOfRiskMode == McRegressionModel::MarketPriceOfRiskMode::NumeraireChange) {
        tmp *= exp(-logdqdp_.at(s));
    }
    return tmp;
}

Real GaussianCam::getFxSpot(const Size idx) const { return fxSpots_.at(idx)->value(); }

RandomVariable GaussianCam::npv(const RandomVariable& amount, const Date& obsdate, const Filter& filter,
                                const QuantLib::ext::optional<long>& memSlot, const RandomVariable& addRegressor1,
                                const RandomVariable& addRegressor2) const {

    calculate();

    // short cut, if amount is deterministic and no memslot is given

    if (amount.deterministic() && !memSlot)
        return amount;

    // if obsdate is today, take a plain expectation

    if (obsdate == referenceDate())
        return expectation(amount);

    // build the state

    std::vector<const RandomVariable*> state;

    if (conditionalExpectationUseAsset_ && !underlyingPaths_.empty()) {
        for (auto const& r : underlyingPaths_.at(obsdate))
            state.push_back(&r);
    }

    // TODO we include zero vol ir states here, we could exclude them
    if (conditionalExpectationUseIr_) {
        for (auto const& r : irStates_.at(obsdate))
            state.push_back(&r);
    }

    // valid for both DK and JY
    if (conditionalExpectationUseInf_) {
        for (auto const& r : infStates_.at(obsdate)) {
            state.push_back(&r.first);
            state.push_back(&r.second);
        }
    }

    Size nModelStates = state.size();

    // if memSlot is given we have to make sure the state always has the same size
    if (addRegressor1.initialised() && (memSlot || !addRegressor1.deterministic()))
        state.push_back(&addRegressor1);
    if (addRegressor2.initialised() && (memSlot || !addRegressor2.deterministic()))
        state.push_back(&addRegressor2);

    Size nAddReg = state.size() - nModelStates;

    // if the state is empty, return the plain expectation (no conditioning)

    if (state.empty()) {
        return expectation(amount);
    }

    // the regression model is given by coefficients and an optional coordinate transform

    Array coeff;
    Matrix coordinateTransform;
    Size minSize = std::min(size(), trainingSamples());
    // if a memSlot is given and coefficients / coordinate transform are stored, we use them

    bool haveStoredModel = false;

    if (memSlot) {
        if (auto it = storedRegressionModel_.find(*memSlot); it != storedRegressionModel_.end()) {
            coeff = std::get<0>(it->second);
            minSize = coeff.size();
            coordinateTransform = std::get<2>(it->second);
            QL_REQUIRE(std::get<1>(it->second) == state.size(),
                       "GaussianCam::npv(): stored regression coefficients at mem slot "
                           << *memSlot << " are for state size " << std::get<1>(it->second) << ", actual state size is "
                           << state.size() << " (before possible coordinate transform).");
            haveStoredModel = true;
        }
    }

    // if we do not have retrieved a model in the previous step, we create it now

    std::vector<RandomVariable> transformedState;

    if (!haveStoredModel) {

        // factor reduction to reduce dimensionalitty and handle collinearity

        if (params_.regressionVarianceCutoff != Null<Real>()) {
            coordinateTransform = pcaCoordinateTransform(state, params_.regressionVarianceCutoff);
            transformedState = applyCoordinateTransform(state, coordinateTransform);
            state = vec2vecptr(transformedState);
        }

        // weights (if applicable)
        RandomVariable weights(size(), 1.0);
        if (params_.marketPriceOfRiskMode == McRegressionModel::MarketPriceOfRiskMode::WeightedRegression) {
            // instead of using the last simulation date, we could use the last date relevant
            // for cashflow estimation (especially when doing amc exposure simulation)
            weights = exp(logdqdp_.at(*effectiveSimulationDates_.rbegin()));
        }

        /* train coefficients, note that we compound amount back to obsDate before training, in line
           with the general conventions in (classic) AMC */
        coeff = regressionCoefficients(
            amount * getNumeraire(obsdate), state,
            multiPathBasisSystem(state.size(), params_.regressionOrder, params_.polynomType, {}, minSize), filter,
            weights, RandomVariableRegressionMethod::QR);
        DLOG("GaussianCam::npv(" << ore::data::to_string(obsdate) << "): regression coefficients are " << coeff
                                 << " (got model state size " << nModelStates << " and " << nAddReg
                                 << " additional regressors, coordinate transform " << coordinateTransform.columns()
                                 << " -> " << coordinateTransform.rows() << ")");

        // store model if requried

        if (memSlot) {
            storedRegressionModel_[*memSlot] = std::make_tuple(coeff, nModelStates + nAddReg, coordinateTransform);
        }

    } else {

        // apply the stored coordinate transform to the state

        if (!coordinateTransform.empty()) {
            transformedState = applyCoordinateTransform(state, coordinateTransform);
            state = vec2vecptr(transformedState);
        }
    }

    /* compute conditional expectation and return the result, deflated to t=0 (see above for the compounding of
       the regressand) */

    return conditionalExpectation(
               state, multiPathBasisSystem(state.size(), params_.regressionOrder, params_.polynomType, {}, minSize),
               coeff) /
           getNumeraire(obsdate);
}

void GaussianCam::toggleTrainingPaths() const {
    std::swap(underlyingPaths_, underlyingPathsTraining_);
    std::swap(irStates_, irStatesTraining_);
    std::swap(logdqdp_, logdqdpTraining_);
    std::swap(infStates_, infStatesTraining_);
    inTrainingPhase_ = !inTrainingPhase_;
    irIndexValueCache_.clear();
}

Size GaussianCam::trainingSamples() const { return params_.trainingSamples; }

void GaussianCam::injectPaths(const std::vector<QuantLib::Real>* pathTimes,
                              const std::vector<std::vector<QuantExt::RandomVariable>>* paths,
                              const std::vector<size_t>* pathIndexes, const std::vector<size_t>* timeIndexes) {

    if (pathTimes == nullptr) {
        // reset injected path data
        injectedPathTimes_ = nullptr;
        injectedPaths_ = nullptr;
        injectedPathRelevantPathIndexes_ = nullptr;
        injectedPathRelevantTimeIndexes_ = nullptr;
        return;
    }

    QL_REQUIRE(!pathTimes->empty(), "GaussianCam::injectPaths(): injected path times empty");

    QL_REQUIRE(pathTimes->size() == paths->size(), "GaussianCam::injectPaths(): path times ("
                                                       << pathTimes->size() << ") must match path size ("
                                                       << paths->size() << ")");

    QL_REQUIRE(pathIndexes->size() == timeIndexes->size(),
               "GaussianCam::injectPaths(): path indexes size ("
                   << pathIndexes->size() << ") must match time indexes size (" << timeIndexes->size() << ")");

    QL_REQUIRE(projectedStateProcessIndices_.size() == cam_->dimension(),
               "GaussianCam::injectPaths(): number of projected state process indices ("
                   << projectedStateProcessIndices_.size() << ") must match model dimension (" << cam_->dimension());

    Size maxProjectedStateProcessIndex =
        *std::max_element(projectedStateProcessIndices_.begin(), projectedStateProcessIndices_.end());

    for (auto const& v : *paths) {
        QL_REQUIRE(v.size() > maxProjectedStateProcessIndex, "GaussianCam::injectPaths(): dimension of variates ("
                                                                 << v.size()
                                                                 << ") must cover max projected state process index ("
                                                                 << maxProjectedStateProcessIndex << ")");
        overwriteModelSize_ = v.front().size();
    }

    injectedPathTimes_ = pathTimes;
    injectedPaths_ = paths;
    injectedPathRelevantPathIndexes_ = pathIndexes;
    injectedPathRelevantTimeIndexes_ = timeIndexes;
    update();
}

void GaussianCam::populateAdditionalResultsPathLevel() const {

    std::vector<PathLevelResult> pathLevelResults;

    for (auto const& [d, p] : underlyingPaths_) {
        for (Size i = 0; i < indices_.size(); ++i) {
            PathLevelResult r;
            r.resultId = indices_[i].name();
            r.index = i;
            r.date = d;
            r.time = timeFromReference(d);
            r.values = static_cast<std::vector<double>>(p[i]);
            pathLevelResults.push_back(r);
        }
        for (Size i = 0; i < irIndices_.size(); ++i) {
            PathLevelResult r;
            r.resultId = irIndices_[i].first.name();
            r.index = i;
            r.date = d;
            r.time = timeFromReference(d);
            r.values = static_cast<std::vector<double>>(getIrIndexValue(i, d));
            pathLevelResults.push_back(r);
        }
        PathLevelResult r;
        r.resultId = "NUMERAIRE";
        r.date = d;
        r.time = timeFromReference(d);
        r.values = static_cast<std::vector<double>>(getNumeraire(d));
        pathLevelResults.push_back(r);
    }

    additionalResultsPathLevel_["gaussiancam_results_pathlevel"] = pathLevelResults;
}

RandomVariable GaussianCam::getFutureBarrierProb(const std::string& index, const Date& obsdate1, const Date& obsdate2,
                                                  const RandomVariable& barrier, const bool above) const {

    // This is a modified version of BlackScholes::getFutureBarrierProb(), adapted for the CAM parametrisation.

    // get path values at the two endpoints
    RandomVariable v1 = eval(index, obsdate1, Null<Date>());
    RandomVariable v2 = eval(index, obsdate2, Null<Date>());

    // check barrier at endpoints
    Filter barrierHit(barrier.size(), false);
    if (above) {
        barrierHit = barrierHit || v1 >= barrier;
        barrierHit = barrierHit || v2 >= barrier;
    } else {
        barrierHit = barrierHit || v1 <= barrier;
        barrierHit = barrierHit || v2 <= barrier;
    }

    RandomVariable result(barrierHit, 1.0, 0.0);

    // IR/INF indices are not supported for the continuous barrier probability computation
    auto ir = std::find_if(irIndices_.begin(), irIndices_.end(),
                           [&index](const std::pair<IndexInfo, QuantLib::ext::shared_ptr<InterestRateIndex>>& p) {
                               return p.first.name() == index;
                           });
    auto inf = std::find_if(infIndices_.begin(), infIndices_.end(),
                            [&index](const std::pair<IndexInfo, QuantLib::ext::shared_ptr<ZeroInflationIndex>>& p) {
                                return p.first.name() == index;
                            });
    QL_REQUIRE(ir == irIndices_.end() && inf == infIndices_.end(),
               "GaussianCam::getFutureBarrierProb(): index '"
                   << index << "' is an IR or INF index, which is not supported");

    // resolve FX index to GENERIC form (same as in ModelImpl::eval())
    IndexInfo indexInfo(index);
    if (indexInfo.isFx())
        indexInfo = IndexInfo("FX-GENERIC-" + indexInfo.fx()->sourceCurrency().code() + "-" +
                              indexInfo.fx()->targetCurrency().code());

    // look for the index directly in indices_; if not found, try to triangulate an FX index
    // (see also BlackScholes::getFutureBarrierProb())
    Size ind1 = Null<Size>(), ind2 = Null<Size>();
    auto it = std::find(indices_.begin(), indices_.end(), indexInfo);
    if (it != indices_.end()) {
        ind1 = std::distance(indices_.begin(), it);
    } else {
        QL_REQUIRE(indexInfo.isFx(),
                   "GaussianCam::getFutureBarrierProb(): index '" << index << "' not found in model");
        if (indexInfo.fx()->sourceCurrency() != indexInfo.fx()->targetCurrency()) {
            for (Size i = 0; i < indexCurrencies_.size(); ++i) {
                if (indices_[i].isFx()) {
                    if (indexInfo.fx()->sourceCurrency().code() == indexCurrencies_[i])
                        ind1 = i;
                    if (indexInfo.fx()->targetCurrency().code() == indexCurrencies_[i])
                        ind2 = i;
                }
            }
        }
    }

    // get the integrated variance of log(S) over [obsdate1, obsdate2] from the CAM parametrisation
    Real t1 = timeFromReference(obsdate1);
    Real t2 = timeFromReference(obsdate2);
    Real variance = 0.0;

    if ((ind1 != Null<Size>() && ind2 == Null<Size>()) || (ind2 != Null<Size>() && ind1 == Null<Size>())) {
        // index directly found or a reverse fx pair of a directly found index
        Size ind = ind1 != Null<Size>() ? ind1 : ind2;
        if (indices_[ind].isFx()) {
            Size ccyIdx = cam_->ccyIndex(parseCurrency(indexCurrencies_[ind]));
            QL_REQUIRE(ccyIdx > 0, "GaussianCam::getFutureBarrierProb(): FX index is base currency");
            variance = cam_->fxbs(ccyIdx - 1)->variance(t2) - cam_->fxbs(ccyIdx - 1)->variance(t1);
        } else if (eqIndexInCam_[ind] != Null<Size>()) {
            variance = cam_->eqbs(eqIndexInCam_[ind])->variance(t2) -
                       cam_->eqbs(eqIndexInCam_[ind])->variance(t1);
        } else {
            QL_FAIL("GaussianCam::getFutureBarrierProb(): index '" << index << "' is not FX or EQ");
        }
    } else if (ind1 != Null<Size>() && ind2 != Null<Size>()) {
        // triangulated FX: log(S1/S2) = log(S1/base) - log(S2/base)
        // variance = var1 + var2 - 2 * corr * sqrt(var1 * var2)
        Size ccyIdx1 = cam_->ccyIndex(parseCurrency(indexCurrencies_[ind1]));
        Size ccyIdx2 = cam_->ccyIndex(parseCurrency(indexCurrencies_[ind2]));
        QL_REQUIRE(ccyIdx1 > 0 && ccyIdx2 > 0,
                   "GaussianCam::getFutureBarrierProb(): triangulated FX index leg is base currency");
        Real var1 = cam_->fxbs(ccyIdx1 - 1)->variance(t2) - cam_->fxbs(ccyIdx1 - 1)->variance(t1);
        Real var2 = cam_->fxbs(ccyIdx2 - 1)->variance(t2) - cam_->fxbs(ccyIdx2 - 1)->variance(t1);
        Real corr = cam_->correlation(CrossAssetModel::AssetType::FX, ccyIdx1 - 1,
                                      CrossAssetModel::AssetType::FX, ccyIdx2 - 1);
        variance = var1 + var2 - 2.0 * corr * std::sqrt(var1 * var2);
    }
    // if both ind1 and ind2 are null (trivial CCY-CCY FX), variance stays zero

    // apply the reflection principle to estimate the continuous barrier hit probability
    // see e.g. formulas 2, 4 in Emmanuel Gobet, Advanced Monte Carlo methods for barrier and related exotic options
    if (!QuantLib::close_enough(variance, 0.0)) {
        RandomVariable eps(barrier.size(), 1E-14);
        RandomVariable hitProb = exp(RandomVariable(barrier.size(), -2.0 / variance) *
                                     log(v1 / max(barrier, eps)) * log(v2 / max(barrier, eps)));
        result = result + applyInverseFilter(hitProb, barrierHit);
    }

    return result;
}

} // namespace data
} // namespace ore
