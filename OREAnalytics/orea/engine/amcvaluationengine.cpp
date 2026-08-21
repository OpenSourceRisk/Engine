/*
 Copyright (C) 2017 Quaternion Risk Management Ltd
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

#include <orea/engine/amcvaluationengine.hpp>

#include <orea/app/structuredanalyticserror.hpp>
#include <orea/cube/inmemorycube.hpp>
#include <orea/engine/cpuaffinity.hpp>
#include <orea/engine/observationmode.hpp>
#include <orea/engine/pathdata.hpp>

#include <ored/marketdata/clonedloader.hpp>
#include <ored/marketdata/todaysmarket.hpp>
#include <ored/model/crossassetmodelbuilder.hpp>
#include <ored/portfolio/enginefactory.hpp>
#include <ored/portfolio/optionwrapper.hpp>
#include <ored/portfolio/structuredtradeerror.hpp>
#include <ored/portfolio/tradeutils.hpp>
#include <ored/utilities/to_string.hpp>

#include <qle/indexes/fallbackiborindex.hpp>
#include <qle/instruments/payment.hpp>
#include <qle/methods/multipathgeneratorbase.hpp>
#include <qle/methods/multipathvariategenerator.hpp>
#include <qle/models/lgmimpliedyieldtermstructure.hpp>
#include <qle/pricingengines/mcmultilegbaseengine.hpp>

#include <boost/timer/timer.hpp>

#include <algorithm>
#include <future>

using namespace ore::data;
using namespace ore::analytics;

namespace ore {
namespace analytics {

struct AmcTradeInfo {

    struct AmcCalculator {
        QuantLib::ext::shared_ptr<QuantExt::AmcCalculator> calculator;
        Real multiplier = 1.0;
        Size currencyIndex = 0;
    };

    struct Fee {
        Size ccyIndex;
        Real amount;
        Date payDate;
    };

    std::string tradeId;
    std::string tradeType;
    Size tradeCubeIndex;
    std::vector<Fee> fees;
    std::vector<AmcCalculator> amcCalculators;
};

namespace {

Real fx(const std::vector<std::vector<std::vector<Real>>>& fxBuffer, const Size ccyIndex, const Size timeIndex,
        const Size sample) {
    if (ccyIndex == 0)
        return 1.0;
    return fxBuffer[ccyIndex - 1][timeIndex][sample];
}

Real state(const std::vector<std::vector<std::vector<Real>>>& irStateBuffer, const Size ccyIndex, const Size timeIndex,
           const Size sample) {
    return irStateBuffer[ccyIndex][timeIndex][sample];
}

Real numRatio(const QuantLib::ext::shared_ptr<CrossAssetModel>& model,
              const std::vector<std::vector<std::vector<Real>>>& irStateBuffer, const Size ccyIndex,
              const Size timeIndex, const Real time, const Size sample) {
    if (ccyIndex == 0)
        return 1.0;
    Real state_base = state(irStateBuffer, 0, timeIndex, sample);
    Real state_curr = state(irStateBuffer, ccyIndex, timeIndex, sample);
    return model->numeraire(ccyIndex, time, state_curr) / model->numeraire(0, time, state_base);
}

Real num(const QuantLib::ext::shared_ptr<CrossAssetModel>& model,
         const std::vector<std::vector<std::vector<Real>>>& irStateBuffer, const Size ccyIndex, const Size timeIndex,
         const Real time, const Size sample) {
    Real state_curr = state(irStateBuffer, ccyIndex, timeIndex, sample);
    return model->numeraire(ccyIndex, time, state_curr);
}

Real discount(const QuantLib::ext::shared_ptr<CrossAssetModel>& model,
              const std::vector<std::vector<std::vector<Real>>>& irStateBuffer, const Size ccyIndex,
              const Size timeIndex, const Real t, const Real T, const Size sample) {
    Real state_curr = state(irStateBuffer, ccyIndex, timeIndex, sample);
    return model->discountBond(ccyIndex, t, T, state_curr);
}

void copyToRow(const RandomVariable& source, std::vector<double>& target) {
    QL_REQUIRE(source.size() == target.size(), "copyToRow(): source and target size mismatch");
    if (source.deterministic())
        std::fill(target.begin(), target.end(), source[0]);
    else
        std::copy(source.data(), source.data() + source.size(), target.begin());
}

RandomVariable vectorisedNumeraire(const QuantLib::ext::shared_ptr<CrossAssetModel>& model, const Time t,
                                   const RandomVariable& x) {
    const auto& parametrization = model->irlgm1f(0);
    const Real Ht = parametrization->H(t);
    const Real c1 = std::exp(0.5 * Ht * Ht * parametrization->zeta(t)) /
                    parametrization->termStructure()->discount(t);
    const Real c2 = std::exp(Ht);
    return c1 * pow(RandomVariable(x.size(), c2), x);
}

RandomVariable vectorisedIndexFixing(
    const QuantLib::ext::shared_ptr<CrossAssetModel>& model,
    const QuantLib::ext::shared_ptr<LgmImpliedYtsFwdFwdCorrected>& indexCurve,
    const QuantLib::ext::shared_ptr<IborIndex>& index, const Size ccyIndex, const Date& referenceDate,
    const Date& fixingDate, const RandomVariable& x) {
    const Date valueDate = index->valueDate(fixingDate);
    const Date maturityDate = index->maturityDate(valueDate);
    const auto& parametrization = model->irlgm1f(ccyIndex);
    const Time referenceTime = parametrization->termStructure()->timeFromReference(referenceDate);
    const Time valueTime = referenceTime + indexCurve->dayCounter().yearFraction(referenceDate, valueDate);
    const Time maturityTime = referenceTime + indexCurve->dayCounter().yearFraction(referenceDate, maturityDate);
    const Real Ht = parametrization->H(referenceTime);
    const Real zeta = parametrization->zeta(referenceTime);
    const Real discountAtTime = index->forwardingTermStructure()->discount(referenceTime);
    const Real valueH = parametrization->H(valueTime);
    const Real maturityH = parametrization->H(maturityTime);
    const RandomVariable valueDiscount =
        exp(-(valueH - Ht) * x - 0.5 * (valueH * valueH - Ht * Ht) * zeta) *
        index->forwardingTermStructure()->discount(valueTime) / discountAtTime;
    const RandomVariable maturityDiscount =
        exp(-(maturityH - Ht) * x - 0.5 * (maturityH * maturityH - Ht * Ht) * zeta) *
        index->forwardingTermStructure()->discount(maturityTime) / discountAtTime;
    return (valueDiscount / maturityDiscount - 1.0) /
           index->dayCounter().yearFraction(valueDate, maturityDate);
}

std::vector<QuantExt::RandomVariable>
simulatePathInterface2(const QuantLib::ext::shared_ptr<AmcCalculator>& amcCalc, const std::vector<Real>& pathTimes,
                       const std::vector<std::vector<RandomVariable>>& paths, const std::vector<size_t>& pathIdx,
                       const std::vector<size_t>& timeIdx, const std::string& tradeLabel,
                       const std::string& tradeType) {
    QL_REQUIRE(pathIdx.size() == timeIdx.size(),
               "internal error, mismatch between relevant path idx and timegrid idx, please contact dev");
    try {
        return amcCalc->simulatePath(pathTimes, paths, pathIdx, timeIdx);
    } catch (const std::exception& e) {
        StructuredTradeErrorMessage(tradeLabel, tradeType, "error during amc path simulation for trade.", e.what())
            .log();
        return std::vector<QuantExt::RandomVariable>(pathIdx.size() + 1, RandomVariable(paths.front().front().size()));
    }
}

std::vector<QuantExt::RandomVariable>
feeContributions(const QuantLib::ext::shared_ptr<ScenarioGeneratorData>& sgd, const Date& asof, const Size samples,
                 const std::vector<AmcTradeInfo::Fee>& tradeFees,
                 const QuantLib::ext::shared_ptr<CrossAssetModel>& model,
                 const std::vector<std::vector<std::vector<Real>>>& fxBuffer,
                 const std::vector<std::vector<std::vector<Real>>>& irStateBuffer) {
    std::vector<QuantExt::RandomVariable> result;
    for (Size k = 0; k < sgd->getGrid()->timeGrid().size(); ++k) {
        Date simDate = k == 0 ? asof : sgd->getGrid()->dates()[k - 1];
        // slight approximation: we treat premiums as seen from the closeout date the same as if priced from the
        // the valuation date in sticky date mode with mpor grid
        if (k == 0 || !sgd->withCloseOutLag() || !sgd->withMporStickyDate() ||
            sgd->getGrid()->isValuationDate()[k - 1]) {
            result.push_back(RandomVariable(samples, 0.0));
            if (tradeFees.empty())
                continue;
            for (Size i = 0; i < samples; ++i) {
                Real tmp = 0.0;
                for (Size f = 0; f < tradeFees.size(); ++f) {
                    if (tradeFees[f].payDate > simDate) {
                        Real t = sgd->getGrid()->timeGrid()[k];
                        Real T = model->irModel(0)->termStructure()->timeFromReference(tradeFees[f].payDate);
                        tmp += tradeFees[f].amount * fx(fxBuffer, tradeFees[f].ccyIndex, k, i) *
                               discount(model, irStateBuffer, tradeFees[f].ccyIndex, k, t, T, i) *
                               num(model, irStateBuffer, 0, k, t, i);
                    }
                }
                result.back().set(i, tmp);
            }
        }
    }
    return result;
}

PathData getPathData(const QuantLib::ext::shared_ptr<QuantExt::CrossAssetModel>& model,
                     const QuantLib::ext::shared_ptr<ore::analytics::ScenarioGeneratorData>& sgd,
                     const std::size_t nSamples, const std::string& amcPathDataInput,
                     const std::string& amcPathDataOutput) {
    PathData data;

    if (!amcPathDataInput.empty()) {
        LOG("Deserialize paths, fx and irState buffers from '" << amcPathDataInput << "'");
        std::ifstream is(amcPathDataInput, std::ios::binary);
        boost::archive::binary_iarchive ia(is, boost::archive::no_header);
        ia >> data;
        is.close();
    } else {

        LOG("Generate paths, fill internal fx and irState buffers...");

        // set up cache for paths

        QL_REQUIRE(sgd->getGrid()->timeGrid().size() > 0, "AMCValuationEngine: empty time grid given");

        auto process = model->stateProcess();
        Size nStates = process->size();
        if (auto tmp = QuantLib::ext::dynamic_pointer_cast<CrossAssetStateProcess>(process)) {
            tmp->resetCache(sgd->getGrid()->timeGrid().size() - 1);
        }

        // set up buffers for fx rates and ir states that we need below for the runs against interface 1 and 2
        // we set these buffers up on the full grid (i.e. valuation + close-out dates, also including the T0 date)

        data.fxBuffer.resize(
            model->components(CrossAssetModel::AssetType::FX),
            std::vector<std::vector<Real>>(sgd->getGrid()->dates().size() + 1, std::vector<Real>(nSamples)));
        data.irStateBuffer.resize(
            model->components(CrossAssetModel::AssetType::IR),
            std::vector<std::vector<Real>>(sgd->getGrid()->dates().size() + 1, std::vector<Real>(nSamples)));
        data.pathTimes =
            std::vector<Real>(std::next(sgd->getGrid()->timeGrid().begin(), 1), sgd->getGrid()->timeGrid().end());
        data.paths.resize(data.pathTimes.size(), std::vector<RandomVariable>(nStates, RandomVariable(nSamples)));

        // fill fx buffer, ir state buffer, paths

        Size timeStepsPerYear = sgd->timeStepsPerYear() == Null<Size>() ? 0 : sgd->timeStepsPerYear();
        Size steps = std::max(std::lround(timeStepsPerYear * sgd->getGrid()->timeGrid().back() + 0.5), 1l);
        std::vector<double> times(sgd->getGrid()->timeGrid().begin(), sgd->getGrid()->timeGrid().end());
        TimeGrid processTimeGrid(times.begin(), times.end(), steps);

        std::vector<Size> gridIndexInPath;
        for (Size i = 0; i < sgd->getGrid()->timeGrid().size(); ++i) {
            gridIndexInPath.push_back(processTimeGrid.closestIndex(sgd->getGrid()->timeGrid()[i]));
            QL_REQUIRE(QuantLib::close_enough(processTimeGrid[gridIndexInPath.back()], sgd->getGrid()->timeGrid()[i]),
                       "getPathData(): time in timeGrid (" << sgd->getGrid()->timeGrid()[i]
                                                           << ") is not found in process time grid.");
        }

        auto pathGenerator = makeMultiPathGenerator(sgd->sequenceType(), process, processTimeGrid, sgd->seed(),
                                                    sgd->ordering(), sgd->directionIntegers());

        for (Size i = 0; i < nSamples; ++i) {
            const auto& path = pathGenerator->next().value;
            for (Size k = 0; k < data.fxBuffer.size(); ++k) {
                for (Size j = 0; j < sgd->getGrid()->timeGrid().size(); ++j) {
                    data.fxBuffer[k][j][i] =
                        std::exp(path[model->pIdx(CrossAssetModel::AssetType::FX, k)][gridIndexInPath[j]]);
                }
            }
            for (Size k = 0; k < data.irStateBuffer.size(); ++k) {
                for (Size j = 0; j < sgd->getGrid()->timeGrid().size(); ++j) {
                    data.irStateBuffer[k][j][i] =
                        path[model->pIdx(CrossAssetModel::AssetType::IR, k)][gridIndexInPath[j]];
                }
            }

            for (Size k = 0; k < nStates; ++k) {
                for (Size j = 0; j < data.pathTimes.size(); ++j) {
                    data.paths[j][k].set(i, path[k][gridIndexInPath[j + 1]]);
                }
            }
        }
    }

    if (!amcPathDataOutput.empty()) {
        LOG("Serialize paths, fx and irState buffers to'" << amcPathDataOutput << "'");
        std::ofstream os(amcPathDataOutput, std::ios::binary);
        boost::archive::binary_oarchive oa(os, boost::archive::no_header);
        oa << data;
        os.close();
    }

    return data;
}

void populateAsd(const QuantLib::ext::shared_ptr<QuantExt::CrossAssetModel>& model,
                 const QuantLib::ext::shared_ptr<ore::data::Market>& market,
                 const QuantLib::ext::shared_ptr<ore::analytics::ScenarioGeneratorData>& sgd,
                 const std::size_t nSamples, QuantLib::ext::shared_ptr<ore::analytics::AggregationScenarioData> asd,
                 const std::vector<string>& aggDataIndices, const std::vector<string>& aggDataCurrencies,
                 const Size aggDataNumberCreditStates, const PathData& pathData) {

    if (asd == nullptr)
        return;

    // prepare for asd writing

    std::vector<Size> asdCurrencyIndex; // FX Spots
    std::vector<string> asdCurrencyCode;
    std::vector<QuantLib::ext::shared_ptr<LgmImpliedYtsFwdFwdCorrected>> asdIndexCurve; // Ibor Indices
    std::vector<QuantLib::ext::shared_ptr<Index>> asdIndex;
    std::vector<QuantLib::ext::shared_ptr<IborIndex>> asdOriginalIndex;
    std::vector<Size> asdIndexIndex;
    std::vector<string> asdIndexName;
    LOG("Collect information for aggregation scenario data...");
    // fx spots
    for (auto const& c : aggDataCurrencies) {
        Currency cur = parseCurrency(c);
        if (cur == model->irlgm1f(0)->currency())
            continue;
        Size ccyIndex = model->ccyIndex(cur);
        asdCurrencyIndex.push_back(ccyIndex);
        asdCurrencyCode.push_back(c);
    }
    // ibor indices
    for (auto const& i : aggDataIndices) {
        QuantLib::ext::shared_ptr<IborIndex> tmp;
        try {
            tmp = *market->iborIndex(i);
        } catch (const std::exception& e) {
            ALOG("index \"" << i << "\" not found in market, skipping. (" << e.what() << ")");
        }
        Size ccyIndex = model->ccyIndex(tmp->currency());
        asdIndexCurve.push_back(QuantLib::ext::make_shared<LgmImpliedYtsFwdFwdCorrected>(
            Handle<LGM>(model->lgm(ccyIndex)), tmp->forwardingTermStructure()));
        asdIndex.push_back(tmp->clone(Handle<YieldTermStructure>(asdIndexCurve.back())));
        asdOriginalIndex.push_back(tmp);
        asdIndexIndex.push_back(ccyIndex);
        asdIndexName.push_back(i);
    }

    // generate ASD

    LOG("Write ASD...");

    if (QuantLib::ext::dynamic_pointer_cast<InMemoryAggregationScenarioData>(asd) != nullptr) {
        auto numeraireRawData = asd->rawData(AggregationScenarioDataType::Numeraire, "");
        std::vector<std::vector<std::vector<double>>*> fxSpotRawData;
        std::vector<std::vector<std::vector<double>>*> indexRawData;
        std::vector<std::vector<std::vector<double>>*> creditStateRawData;
        for (const auto& c : asdCurrencyCode)
            fxSpotRawData.push_back(asd->rawData(AggregationScenarioDataType::FXSpot, c));
        for (const auto& i : asdIndexName)
            indexRawData.push_back(asd->rawData(AggregationScenarioDataType::IndexFixing, i));
        for (Size j = 0; j < aggDataNumberCreditStates; ++j)
            creditStateRawData.push_back(
                asd->rawData(AggregationScenarioDataType::CreditState, std::to_string(j)));

        Size dateIndex = 0;
        for (Size k = 1; k < sgd->getGrid()->timeGrid().size(); ++k) {
            if (!sgd->getGrid()->isValuationDate()[k - 1])
                continue;

            const Time t = sgd->getGrid()->timeGrid()[k];
            const Date d = sgd->getGrid()->dates()[k - 1];
            // Match the scalar LGM calculation order so frozen ASD output remains byte-identical.
            copyToRow(vectorisedNumeraire(model, t, pathData.paths[k - 1][0]), (*numeraireRawData)[dateIndex]);

            for (Size j = 0; j < asdCurrencyIndex.size(); ++j)
                (*fxSpotRawData[j])[dateIndex] = pathData.fxBuffer[asdCurrencyIndex[j] - 1][k];

            for (Size j = 0; j < asdIndex.size(); ++j) {
                auto& target = (*indexRawData[j])[dateIndex];
                if (auto fb = QuantLib::ext::dynamic_pointer_cast<FallbackIborIndex>(asdIndex[j])) {
                    auto index = fb->rfrIndex();
                    for (Size i = 0; i < nSamples; ++i) {
                        asdIndexCurve[j]->move(d, state(pathData.irStateBuffer, asdIndexIndex[j], k, i));
                        target[i] = index->fixing(index->fixingCalendar().adjust(d));
                    }
                } else {
                    const Date fixingDate = asdOriginalIndex[j]->fixingCalendar().adjust(d);
                    const auto& x =
                        pathData.paths[k - 1][model->pIdx(CrossAssetModel::AssetType::IR, asdIndexIndex[j])];
                    copyToRow(vectorisedIndexFixing(model, asdIndexCurve[j], asdOriginalIndex[j], asdIndexIndex[j], d,
                                                    fixingDate, x),
                              target);
                }
            }

            for (Size j = 0; j < aggDataNumberCreditStates; ++j)
                copyToRow(pathData.paths[k - 1][model->pIdx(CrossAssetModel::AssetType::CrState, j)],
                          (*creditStateRawData[j])[dateIndex]);

            ++dateIndex;
        }
        return;
    }

    for (Size i = 0; i < nSamples; ++i) {

        Size dateIndex = 0;
        for (Size k = 1; k < sgd->getGrid()->timeGrid().size(); ++k) {
            // only write asd on valuation dates
            if (!sgd->getGrid()->isValuationDate()[k - 1])
                continue;
            // set numeraire
            asd->set(dateIndex, i, model->numeraire(0, sgd->getGrid()->timeGrid()[k], pathData.paths[k - 1][0][i]),
                     AggregationScenarioDataType::Numeraire);
            // set fx spots
            for (Size j = 0; j < asdCurrencyIndex.size(); ++j) {
                asd->set(dateIndex, i, fx(pathData.fxBuffer, asdCurrencyIndex[j], k, i),
                         AggregationScenarioDataType::FXSpot, asdCurrencyCode[j]);
            }
            // set index fixings
            Date d = sgd->getGrid()->dates()[k - 1];
            for (Size j = 0; j < asdIndex.size(); ++j) {
                asdIndexCurve[j]->move(d, state(pathData.irStateBuffer, asdIndexIndex[j], k, i));
                auto index = asdIndex[j];
                if (auto fb = QuantLib::ext::dynamic_pointer_cast<FallbackIborIndex>(asdIndex[j])) {
                    // proxy fallback ibor index by its rfr index's fixing
                    index = fb->rfrIndex();
                }
                asd->set(dateIndex, i, index->fixing(index->fixingCalendar().adjust(d)),
                         AggregationScenarioDataType::IndexFixing, asdIndexName[j]);
            }
            // set credit states
            for (Size j = 0; j < aggDataNumberCreditStates; ++j) {
                asd->set(dateIndex, i, pathData.paths[k - 1][model->pIdx(CrossAssetModel::AssetType::CrState, j)][i],
                         AggregationScenarioDataType::CreditState, std::to_string(j));
            }
            ++dateIndex;
        }
    }
}

void runCoreEngine(const QuantLib::ext::shared_ptr<ore::data::Portfolio>& portfolio,
                   const QuantLib::ext::shared_ptr<QuantExt::CrossAssetModel>& model,
                   const QuantLib::ext::shared_ptr<ore::data::Market>& market,
                   const QuantLib::ext::shared_ptr<ore::analytics::ScenarioGeneratorData>& sgd,
                   QuantLib::ext::shared_ptr<NPVCube> outputCube,
                   QuantLib::ext::shared_ptr<ProgressIndicator> progressIndicator, const PathData& pathData,
                   bool amcIndividualTrainingInput, bool amcIndividualTrainingOutput) {

    LOG("Run amc core engine...");

    std::ostringstream detail;
    detail << portfolio->size() << " trade" << (portfolio->size() == 1 ? "" : "s");
    progressIndicator->updateProgress(0, portfolio->size(), detail.str());

    // base currency is the base currency of the cam

    Currency baseCurrency = model->irlgm1f(0)->currency();

    // timings

    // reset timing stats
    RandomVariableStats::instance().enabled = true;
    RandomVariableStats::instance().data_ops = 0;
    RandomVariableStats::instance().calc_ops = 0;
    RandomVariableStats::instance().data_timer.start();
    RandomVariableStats::instance().data_timer.stop();
    RandomVariableStats::instance().calc_timer.start();
    RandomVariableStats::instance().calc_timer.stop();
    McEngineStats::instance().other_timer.start();
    McEngineStats::instance().other_timer.stop();
    McEngineStats::instance().path_timer.start();
    McEngineStats::instance().path_timer.stop();
    McEngineStats::instance().calc_timer.start();
    McEngineStats::instance().calc_timer.stop();

    boost::timer::cpu_timer timer, timerTotal;
    Real calibrationTime = 0.0, valuationTime = 0.0, residualTime, totalTime;
    timerTotal.start();

    timer.start();
    Size progressCounter = 0;

    /* extract AMC calculators, fees and some other infos we need from the ore wrapper

       note: we support unpacking

             - ore::data::CompositeInstrumentWrapper
             - QuantLib::CompositeInstrumment, QuantExt::MultiCcyCompositeInstrument

    */

    LOG("Extract AMC Calculators...");

    std::vector<AmcTradeInfo> amcTradeInfo;
    Size numberOfAmcCalculators = 0;

    for (auto const& [tradeId, trade] : portfolio->trades()) {

        // 1 generate data for trade and populate tradeId, tradeType and tradeCubeIndex

        AmcTradeInfo tradeInfo;

        tradeInfo.tradeId = tradeId;
        tradeInfo.tradeType = trade->tradeType();

        if (auto id = outputCube->idsAndIndexes().find(tradeId); id != outputCube->idsAndIndexes().end()) {
            tradeInfo.tradeCubeIndex = id->second;
        } else {
            QL_FAIL("AMCValuationEngine: trade id '" << tradeId << "' is not present in output cube - internal error.");
        }

        try {

            // 2 handle the case of a failed trade

            if (trade->tradeType() == "Failed") {
                continue;
            }

            // 3 unpack CompositeInstrumentWrapper

            auto wrappers = unpackCompositeInstrumentWrappers({trade->instrument()});

            // 4 process the wrappers

            for (auto const& wrapper : wrappers) {

                // 4.1 store main ql instrument and its multipliers in provisional qlInstruments container

                std::set<std::pair<QuantLib::ext::shared_ptr<QuantLib::Instrument>, Real>> qlInstruments{
                    std::make_pair(wrapper->qlInstrument(), wrapper->multiplier() * wrapper->multiplier2())};

                // 4.2 extract fees resp. store non-fees as ql instruments to be processed in qlInstruments container

                for (Size i = 0; i < wrapper->additionalInstruments().size(); ++i) {
                    if (auto p = QuantLib::ext::dynamic_pointer_cast<QuantExt::Payment>(
                            wrapper->additionalInstruments()[i])) {
                        tradeInfo.fees.push_back({});
                        tradeInfo.fees.back().ccyIndex = model->ccyIndex(p->currency());
                        tradeInfo.fees.back().amount = p->cashFlow()->amount() * wrapper->additionalMultipliers()[i];
                        tradeInfo.fees.back().payDate = p->cashFlow()->date();
                    } else {
                        qlInstruments.insert(
                            std::make_pair(wrapper->additionalInstruments()[i], wrapper->additionalMultipliers()[i]));
                    }
                }

                // 4.3 unpack composite ql / qle instruments

                qlInstruments = unpackCompositeInstruments(qlInstruments);

                // 4.4 process qlInstruments

                Size cmpIdx = 0;
                for (auto const& [qlInstrument, multiplier] : qlInstruments) {

                    QuantLib::ext::shared_ptr<AmcCalculator> amcCalc;

                    if (amcIndividualTrainingInput) {
                        string component_filename = "amcTraining_" + tradeId + "_" + std::to_string(cmpIdx);
                        LOG("Deserialising AMC calculator from file " << component_filename);
                        std::ifstream is(component_filename, std::ios::binary);
                        boost::archive::binary_iarchive ia(is, boost::archive::no_header);
                        amcCalc = QuantLib::ext::make_shared<McMultiLegBaseEngine::MultiLegBaseAmcCalculator>();
                        ia >> amcCalc;
                    } else {
                        amcCalc = qlInstrument->result<QuantLib::ext::shared_ptr<AmcCalculator>>("amcCalculator");
                    }

                    AmcTradeInfo::AmcCalculator c;
                    c.calculator = amcCalc;
                    c.multiplier = multiplier;
                    c.currencyIndex = model->ccyIndex(amcCalc->npvCurrency());
                    tradeInfo.amcCalculators.push_back(c);

                    if (amcIndividualTrainingOutput) {
                        string component_filename = "amcTraining_" + tradeId + "_" + std::to_string(cmpIdx);
                        LOG("Serialising AMC calculator to file " << component_filename);
                        std::ofstream os(component_filename, std::ios::binary);
                        boost::archive::binary_oarchive oa(os, boost::archive::no_header);
                        auto tmp = QuantLib::ext::dynamic_pointer_cast<McMultiLegBaseEngine::MultiLegBaseAmcCalculator>(
                            amcCalc);
                        oa << tmp;
                        os.close();
                    }

                    ++cmpIdx;
                    ++numberOfAmcCalculators;
                }

            } // loop over wrappers

            // 5 store the result

            amcTradeInfo.push_back(tradeInfo);

        } catch (const std::exception& e) {

            // 6 error handling, if the trade info is not complete, it is not stored and we throw and exception

            StructuredTradeErrorMessage(trade, "Error building trade for AMC simulation", e.what()).log();
        }
    } // loop over portfolio trades

    timer.stop();
    calibrationTime += timer.elapsed().wall * 1e-9;
    LOG("Extracted " << numberOfAmcCalculators << " AMCCalculators for " << portfolio->size() << " source trades");

    // Run AmcCalculators

    LOG("Run simulation...");
    // set up vectors indicating valuation times, close-out times and all times

    std::vector<size_t> allTimes;
    std::vector<size_t> valuationTimeIdx, closeOutTimeIdx;
    const auto& grid = sgd->getGrid();
    const auto& dates = grid->dates();
    size_t j = 0;
    for (size_t i = 0; i < pathData.pathTimes.size(); ++i) {
        allTimes.push_back(i);
        if (sgd->withCloseOutLag()) {
            auto& d = dates[i];
            if (grid->isValuationDate()[i]) {
                valuationTimeIdx.push_back(i);
                auto closeOutDate = grid->closeOutDateFromValuationDate(d);
                while (j < pathData.pathTimes.size() && dates[j] != closeOutDate) {
                    ++j;
                }
                QL_REQUIRE(j < pathData.pathTimes.size(),
                           "AmcValuationEngine:: couldnt find close out date" << to_string(closeOutDate));
                closeOutTimeIdx.push_back(j);
            }
        }
    }

    // loop over amc trade info, get result and populate cube

    timer.start();

    for (auto const& tradeInfo : amcTradeInfo) {

        auto resFee = feeContributions(sgd, model->irModel(0)->termStructure()->referenceDate(), outputCube->samples(),
                                       tradeInfo.fees, model, pathData.fxBuffer, pathData.irStateBuffer);

        for (auto const& amcCalc : tradeInfo.amcCalculators) {

            if (!sgd->withCloseOutLag()) {
                // no close-out lag, fill depth 0 with npv on path
                auto res = simulatePathInterface2(amcCalc.calculator, pathData.pathTimes, pathData.paths, allTimes,
                                                  allTimes, tradeInfo.tradeId, tradeInfo.tradeType);
                Real v = outputCube->getT0(tradeInfo.tradeCubeIndex, 0);
                outputCube->setT0(v +
                                      res[0].at(0) * fx(pathData.fxBuffer, amcCalc.currencyIndex, 0, 0) *
                                          numRatio(model, pathData.irStateBuffer, amcCalc.currencyIndex, 0, 0.0, 0) *
                                          amcCalc.multiplier +
                                      resFee[0][0],
                                  tradeInfo.tradeCubeIndex, 0);
                for (Size k = 1; k < res.size(); ++k) {
                    Real t = sgd->getGrid()->timeGrid()[k];
                    for (Size i = 0; i < outputCube->samples(); ++i) {
                        Real v = outputCube->get(tradeInfo.tradeCubeIndex, k - 1, i, 0);
                        outputCube->set(
                            v +
                                res[k][i] * fx(pathData.fxBuffer, amcCalc.currencyIndex, k, i) *
                                    numRatio(model, pathData.irStateBuffer, amcCalc.currencyIndex, k, t, i) *
                                    amcCalc.multiplier +
                                resFee[k][i],
                            tradeInfo.tradeCubeIndex, k - 1, i, 0);
                    }
                }
            } else {
                // with close-out lag, fill depth 0 with valuation date npvs, depth 1 with (inflated) close-out npvs
                if (sgd->withMporStickyDate()) {
                    // sticky date mpor mode. simulate the valuation times...
                    auto res =
                        simulatePathInterface2(amcCalc.calculator, pathData.pathTimes, pathData.paths, valuationTimeIdx,
                                               valuationTimeIdx, tradeInfo.tradeId, tradeInfo.tradeType);
                    // ... and then the close-out times, but times moved to the valuation times
                    auto resLag =
                        simulatePathInterface2(amcCalc.calculator, pathData.pathTimes, pathData.paths, closeOutTimeIdx,
                                               valuationTimeIdx, tradeInfo.tradeId, tradeInfo.tradeType);
                    Real v = outputCube->getT0(tradeInfo.tradeCubeIndex, 0);
                    outputCube->setT0(
                        v +
                            res[0].at(0) * fx(pathData.fxBuffer, amcCalc.currencyIndex, 0, 0) *
                                numRatio(model, pathData.irStateBuffer, amcCalc.currencyIndex, 0, 0.0, 0) *
                                amcCalc.multiplier +
                            resFee[0][0],
                        tradeInfo.tradeCubeIndex, 0);
                    int dateIndex = -1;
                    std::map<QuantLib::Date, std::vector<std::tuple<QuantLib::Date, double, size_t>>>
                        closeOutDateToValuationDate;
                    for (Size k = 0; k < sgd->getGrid()->dates().size(); ++k) {

                        Real t = sgd->getGrid()->timeGrid()[k + 1];
                        if (sgd->getGrid()->isCloseOutDate()[k]) {
                            Date closeOutDate = sgd->getGrid()->dates()[k];
                            auto dateIndexIt = closeOutDateToValuationDate.find(closeOutDate);
                            QL_REQUIRE(dateIndexIt != closeOutDateToValuationDate.end() && !dateIndexIt->second.empty(),
                                       "The valuation date needs to before the corresponding close out date");
                            for (const auto& [valuationDate, valuationTime, valuationIndex] : dateIndexIt->second) {
                                for (Size i = 0; i < outputCube->samples(); ++i) {
                                    Real v = outputCube->get(tradeInfo.tradeCubeIndex, valuationIndex, i, 1);
                                    outputCube->set(v +
                                                        resLag[valuationIndex + 1][i] *
                                                            fx(pathData.fxBuffer, amcCalc.currencyIndex, k + 1, i) *
                                                            num(model, pathData.irStateBuffer, amcCalc.currencyIndex,
                                                                k + 1, valuationTime, i) *
                                                            amcCalc.multiplier +
                                                        resFee[valuationIndex + 1][i],
                                                    tradeInfo.tradeCubeIndex, valuationIndex, i, 1);
                                }
                            }
                        }
                        if (sgd->getGrid()->isValuationDate()[k]) {
                            Date valuationDate = sgd->getGrid()->dates()[k];
                            Date closeOutDate = sgd->getGrid()->closeOutDateFromValuationDate(valuationDate);
                            closeOutDateToValuationDate[closeOutDate].push_back(
                                std::make_tuple(valuationDate, t, ++dateIndex));
                            for (Size i = 0; i < outputCube->samples(); ++i) {
                                Real v = outputCube->get(tradeInfo.tradeCubeIndex, dateIndex, i, 0);
                                outputCube->set(v +
                                                    res[dateIndex + 1][i] *
                                                        fx(pathData.fxBuffer, amcCalc.currencyIndex, k + 1, i) *
                                                        numRatio(model, pathData.irStateBuffer, amcCalc.currencyIndex,
                                                                 k + 1, t, i) *
                                                        amcCalc.multiplier +
                                                    resFee[dateIndex + 1][i],
                                                tradeInfo.tradeCubeIndex, dateIndex, i, 0);
                            }
                        }
                    }
                } else {
                    // actual date mpor mode: simulate all times in one go
                    auto res = simulatePathInterface2(amcCalc.calculator, pathData.pathTimes, pathData.paths, allTimes,
                                                      allTimes, tradeInfo.tradeId, tradeInfo.tradeType);
                    Real v = outputCube->getT0(tradeInfo.tradeCubeIndex, 0);
                    outputCube->setT0(
                        v +
                            res[0].at(0) * fx(pathData.fxBuffer, amcCalc.currencyIndex, 0, 0) *
                                numRatio(model, pathData.irStateBuffer, amcCalc.currencyIndex, 0, 0.0, 0) *
                                amcCalc.multiplier +
                            resFee[0][0],
                        tradeInfo.tradeCubeIndex, 0);
                    std::map<QuantLib::Date, std::vector<std::tuple<QuantLib::Date, double, size_t>>>
                        closeOutDateToValuationDate;
                    int dateIndex = -1;
                    for (Size k = 1; k < res.size(); ++k) {
                        Real t = sgd->getGrid()->timeGrid()[k];
                        if (sgd->getGrid()->isCloseOutDate()[k - 1]) {
                            Date closeOutDate = sgd->getGrid()->dates()[k - 1];
                            auto dateIndexIt = closeOutDateToValuationDate.find(closeOutDate);
                            QL_REQUIRE(dateIndexIt != closeOutDateToValuationDate.end() && !dateIndexIt->second.empty(),
                                       "The valuation date needs to before the corresponding close out date");
                            for (const auto& [valuationDate, valuationTime, valuationIndex] : dateIndexIt->second) {
                                for (Size i = 0; i < outputCube->samples(); ++i) {
                                    Real v = outputCube->get(tradeInfo.tradeCubeIndex, valuationIndex, i, 1);
                                    outputCube->set(
                                        v +
                                            res[k][i] * fx(pathData.fxBuffer, amcCalc.currencyIndex, k, i) *
                                                num(model, pathData.irStateBuffer, amcCalc.currencyIndex, k, t, i) *
                                                amcCalc.multiplier +
                                            resFee[k][i],
                                        tradeInfo.tradeCubeIndex, valuationIndex, i, 1);
                                }
                            }
                        }
                        if (sgd->getGrid()->isValuationDate()[k - 1]) {
                            Date valuationDate = sgd->getGrid()->dates()[k - 1];
                            Date closeOutDate = sgd->getGrid()->closeOutDateFromValuationDate(valuationDate);
                            closeOutDateToValuationDate[closeOutDate].push_back(
                                std::make_tuple(valuationDate, t, ++dateIndex));
                            for (Size i = 0; i < outputCube->samples(); ++i) {
                                Real v = outputCube->get(tradeInfo.tradeCubeIndex, dateIndex, i, 0);
                                outputCube->set(
                                    v +
                                        res[k][i] * fx(pathData.fxBuffer, amcCalc.currencyIndex, k, i) *
                                            numRatio(model, pathData.irStateBuffer, amcCalc.currencyIndex, k, t, i) *
                                            amcCalc.multiplier +
                                        resFee[k][i],
                                    tradeInfo.tradeCubeIndex, dateIndex, i, 0);
                            }
                        }
                    }
                }
            }

            // fees are added only once per trade, set them to zero after the first iteration therefore

            std::for_each(resFee.begin(), resFee.end(), [](RandomVariable& r) { r.setAll(0.0); });

        } // loop over amc calculators per trade
        std::ostringstream detail;
        detail << portfolio->size() << " trade" << (portfolio->size() == 1 ? "" : "s");
        progressIndicator->updateProgress(++progressCounter, portfolio->size(), detail.str());
    } // loop over trades
    timer.stop();
    valuationTime += timer.elapsed().wall * 1e-9;

    totalTime = timerTotal.elapsed().wall * 1e-9;
    residualTime = totalTime - (calibrationTime + valuationTime);
    LOG("calibration time     : " << calibrationTime << " sec");
    LOG("valuation time       : " << valuationTime << " sec");
    LOG("residual time        : " << residualTime << " sec");
    LOG("total time           : " << totalTime << " sec");
    LOG("AMCValuationEngine finished for one of possibly multiple threads.");
    LOG("RandomVariableStats  : ");
    LOG("Data Ops             : " << RandomVariableStats::instance().data_ops / 1E6 << " MOPS");
    LOG("Calc Ops             : " << RandomVariableStats::instance().calc_ops / 1E6 << " MOPS");
    LOG("Data Timer           : " << RandomVariableStats::instance().data_timer.elapsed().wall / 1E9 << " sec");
    LOG("Calc Timer           : " << RandomVariableStats::instance().calc_timer.elapsed().wall / 1E9 << " sec");
    LOG("Data Performace      : " << RandomVariableStats::instance().data_ops * 1E3 /
                                         RandomVariableStats::instance().data_timer.elapsed().wall
                                  << " MFLOPS");
    LOG("Calc Performace      : " << RandomVariableStats::instance().calc_ops * 1E3 /
                                         RandomVariableStats::instance().calc_timer.elapsed().wall
                                  << " MFLOPS");
    LOG("MC Other Timer       : " << McEngineStats::instance().other_timer.elapsed().wall / 1E9 << " sec");
    LOG("MC Path Timer        : " << McEngineStats::instance().path_timer.elapsed().wall / 1E9 << " sec");
    LOG("MC Calc Timer        : " << McEngineStats::instance().calc_timer.elapsed().wall / 1E9 << " sec");

} // runCoreEngine()

} // namespace

AMCValuationEngine::AMCValuationEngine(
    const QuantLib::Size nThreads, const QuantLib::Date& today, const QuantLib::Size nSamples,
    const QuantLib::ext::shared_ptr<ore::data::Loader>& loader,
    const QuantLib::ext::shared_ptr<ScenarioGeneratorData>& scenarioGeneratorData,
    const std::vector<string>& aggDataIndices, const std::vector<string>& aggDataCurrencies,
    const Size aggDataNumberCreditStates, const QuantLib::ext::shared_ptr<CrossAssetModelData>& crossAssetModelData,
    const QuantLib::ext::shared_ptr<ore::data::EngineData>& engineData,
    const QuantLib::ext::shared_ptr<ore::data::CurveConfigurations>& curveConfigs,
    const QuantLib::ext::shared_ptr<ore::data::TodaysMarketParameters>& todaysMarketParams,
    const std::string& configurationLgmCalibration, const std::string& configurationFxCalibration,
    const std::string& configurationEqCalibration, const std::string& configurationInfCalibration,
    const std::string& configurationCrCalibration, const std::string& configurationFinalModel,
    const std::string& amcPathDataInput, const std::string& amcPathDataOutput, bool amcIndividualTrainingInput,
    bool amcIndividualTrainingOutput, const QuantLib::ext::shared_ptr<ore::data::ReferenceDataManager>& referenceData,
    const QuantLib::ext::shared_ptr<IborFallbackConfig>& iborFallbackConfig,
    const bool handlePseudoCurrenciesTodaysMarket,
    const std::function<QuantLib::ext::shared_ptr<ore::analytics::NPVCube>(
        const QuantLib::Date&, const std::set<std::string>&, const std::vector<QuantLib::Date>&, const QuantLib::Size)>&
        cubeFactory,
    const QuantLib::ext::shared_ptr<Scenario>& offSetScenario,
    const QuantLib::ext::shared_ptr<ore::analytics::ScenarioSimMarketParameters>& simMarketParams,
    const bool continueOnCalibrationError, const bool allowModelFallbacks, const bool useAtParCouponsCurves,
    const bool useAtParCouponsTrades)
    : useMultithreading_(true), aggDataIndices_(aggDataIndices), aggDataCurrencies_(aggDataCurrencies),
      aggDataNumberCreditStates_(aggDataNumberCreditStates), scenarioGeneratorData_(scenarioGeneratorData),
      amcPathDataInput_(amcPathDataInput), amcPathDataOutput_(amcPathDataOutput),
      amcIndividualTrainingInput_(amcIndividualTrainingInput),
      amcIndividualTrainingOutput_(amcIndividualTrainingOutput), nThreads_(nThreads), today_(today),
      nSamples_(nSamples), loader_(loader), crossAssetModelData_(crossAssetModelData), engineData_(engineData),
      curveConfigs_(curveConfigs), todaysMarketParams_(todaysMarketParams),
      configurationLgmCalibration_(configurationLgmCalibration),
      configurationFxCalibration_(configurationFxCalibration), configurationEqCalibration_(configurationEqCalibration),
      configurationInfCalibration_(configurationInfCalibration),
      configurationCrCalibration_(configurationCrCalibration), configurationFinalModel_(configurationFinalModel),
      referenceData_(referenceData), iborFallbackConfig_(iborFallbackConfig),
      handlePseudoCurrenciesTodaysMarket_(handlePseudoCurrenciesTodaysMarket), cubeFactory_(cubeFactory),
      offsetScenario_(offSetScenario), simMarketParams_(simMarketParams),
      continueOnCalibrationError_(continueOnCalibrationError), allowModelFallbacks_(allowModelFallbacks),
      useAtParCouponsCurves_(useAtParCouponsCurves), useAtParCouponsTrades_(useAtParCouponsTrades) {
#ifndef QL_ENABLE_SESSIONS
    QL_FAIL(
        "AMCValuationEngine requires a build with QL_ENABLE_SESSIONS = ON when ctor multi-threaded runs is called.");
#endif
    QL_REQUIRE(scenarioGeneratorData_->seed() != 0,
               "AMCValuationEngine: path generation uses seed 0 - this might lead to inconsistent results to a classic "
               "simulation run, if both are combined. Consider using a non-zero seed.");
    if (!cubeFactory_)
        cubeFactory_ = [](const QuantLib::Date& asof, const std::set<std::string>& ids,
                          const std::vector<QuantLib::Date>& dates, const Size samples) {
            return QuantLib::ext::make_shared<ore::analytics::InMemoryCubeOpt<double>>(asof, ids, dates, samples);
        };
}

AMCValuationEngine::AMCValuationEngine(const QuantLib::ext::shared_ptr<QuantExt::CrossAssetModel>& model,
                                       const QuantLib::ext::shared_ptr<ScenarioGeneratorData>& scenarioGeneratorData,
                                       const QuantLib::ext::shared_ptr<Market>& market,
                                       const std::vector<string>& aggDataIndices,
                                       const std::vector<string>& aggDataCurrencies,
                                       const Size aggDataNumberCreditStates, const std::string& amcPathDataInput,
                                       const std::string& amcPathDataOutput, bool amcIndividualTrainingInput,
                                       bool amcIndividualTrainingOutput)
    : useMultithreading_(false), aggDataIndices_(aggDataIndices), aggDataCurrencies_(aggDataCurrencies),
      aggDataNumberCreditStates_(aggDataNumberCreditStates), scenarioGeneratorData_(scenarioGeneratorData),
      amcPathDataInput_(amcPathDataInput), amcPathDataOutput_(amcPathDataOutput),
      amcIndividualTrainingInput_(amcIndividualTrainingInput),
      amcIndividualTrainingOutput_(amcIndividualTrainingOutput), model_(model), market_(market) {

    QL_REQUIRE((aggDataIndices.empty() && aggDataCurrencies.empty()) || market != nullptr,
               "AMCValuationEngine: market is required for asd generation");
    QL_REQUIRE(scenarioGeneratorData_->seed() != 0,
               "AMCValuationEngine: path generation uses seed 0 - this might lead to inconsistent results to a classic "
               "simulation run, if both are combined. Consider using a non-zero seed.");
    QL_REQUIRE(
        model->irlgm1f(0)->termStructure()->dayCounter() == scenarioGeneratorData_->getGrid()->dayCounter(),
        "AMCValuationEngine: day counter in simulation parameters ("
            << scenarioGeneratorData_->getGrid()->dayCounter() << ") is different from model day counter ("
            << model->irlgm1f(0)->termStructure()->dayCounter()
            << "), align these e.g. by setting the day counter in the simulation parameters to the model day counter");
}

void AMCValuationEngine::buildCube(const QuantLib::ext::shared_ptr<Portfolio>& portfolio,
                                   QuantLib::ext::shared_ptr<NPVCube>& outputCube) {

    LOG("Starting single-threaded AMCValuationEngine for " << portfolio->size() << " trades, " << outputCube->samples()
                                                           << " samples and "
                                                           << scenarioGeneratorData_->getGrid()->size() << " dates.");

    QL_REQUIRE(!useMultithreading_, "AMCValuationEngine::buildCube() method was called with signature for "
                                    "single-threaded run, but engine was constructed for multi-threaded runs");

    QL_REQUIRE(portfolio->size() > 0, "AMCValuationEngine::buildCube: empty portfolio");

    QL_REQUIRE(outputCube->numIds() == portfolio->trades().size(),
               "cube x dimension (" << outputCube->numIds() << ") "
                                    << "different from portfolio size (" << portfolio->trades().size() << ")");

    QL_REQUIRE(outputCube->numDates() == scenarioGeneratorData_->getGrid()->valuationDates().size(),
               "cube y dimension (" << outputCube->numDates() << ") "
                                    << "different from number of valuation dates ("
                                    << scenarioGeneratorData_->getGrid()->valuationDates().size() << ")");

    try {
        auto pathData =
            getPathData(model_, scenarioGeneratorData_, outputCube->samples(), amcPathDataInput_, amcPathDataOutput_);
        populateAsd(model_, market_, scenarioGeneratorData_, outputCube->samples(), asd_, aggDataIndices_,
                    aggDataCurrencies_, aggDataNumberCreditStates_, pathData);
        // we can use the mt progress indicator here although we are running on a single thread
        runCoreEngine(
            portfolio, model_, market_, scenarioGeneratorData_, outputCube,
            QuantLib::ext::make_shared<ore::analytics::MultiThreadedProgressIndicator>(this->progressIndicators()),
            pathData, amcIndividualTrainingInput_, amcIndividualTrainingOutput_);
    } catch (const std::exception& e) {
        QL_FAIL("Error during amc val engine run: " << e.what());
    }

    LOG("Finished single-threaded AMCValuationEngine run.");
}

void AMCValuationEngine::buildCube(const QuantLib::ext::shared_ptr<ore::data::Portfolio>& portfolio) {

    boost::timer::cpu_timer timer;

    LOG("Starting multi-threaded AMCValuationEngine for "
        << portfolio->size() << " trades, " << nSamples_ << " samples and " << scenarioGeneratorData_->getGrid()->size()
        << " dates.");

    QL_REQUIRE(useMultithreading_, "AMCValuationEngine::buildCube() method was called with signature for "
                                   "multi-threaded run, but engine was constructed for single-threaded runs");

    QL_REQUIRE(portfolio->size() > 0, "AMCValuationEngine::buildCube: empty portfolio");

    // make sure curve configs are read-only to avoid data races

    curveConfigs_->parseAll();

    // split portfolio into nThreads parts (just distribute the trades assuming all are approximately expensive)

    LOG("Splitting portfolio.");

    Size eff_nThreads = std::min(portfolio->size(), nThreads_);

    LOG("portfolio size = " << portfolio->size());
    LOG("nThreads       = " << nThreads_);
    LOG("eff nThreads   = " << eff_nThreads);

    QL_REQUIRE(eff_nThreads > 0, "effective threads are zero, this is not allowed.");

    std::vector<QuantLib::ext::shared_ptr<ore::data::Portfolio>> portfolios;
    for (Size i = 0; i < eff_nThreads; ++i)
        portfolios.push_back(QuantLib::ext::make_shared<ore::data::Portfolio>());

    Size portfolioIndex = 0;
    for (auto const& t : portfolio->trades()) {
        portfolios[portfolioIndex]->add(t.second);
        if (++portfolioIndex >= eff_nThreads)
            portfolioIndex = 0;
    }

    // output the portfolios into strings so that the worker threads can load them from there

    std::vector<std::string> portfoliosAsString;
    for (auto const& p : portfolios) {
        portfoliosAsString.emplace_back(p->toXMLString());
    }

    // log info on the portfolio split

    for (Size i = 0; i < eff_nThreads; ++i) {
        LOG("Portfolio #" << i << " number of trades       : " << portfolios[i]->size());
    }

    // build loaders for each thread as clones of the original one

    LOG("Cloning loaders for " << eff_nThreads << " threads...");
    std::vector<QuantLib::ext::shared_ptr<ore::data::ClonedLoader>> loaders;
    for (Size i = 0; i < eff_nThreads; ++i)
        loaders.push_back(QuantLib::ext::make_shared<ore::data::ClonedLoader>(today_, loader_));

    // build nThreads mini-cubes to which each thread writes its results

    LOG("Build " << eff_nThreads << " mini result cubes...");
    miniCubes_.clear();
    for (Size i = 0; i < eff_nThreads; ++i) {
        miniCubes_.push_back(
            cubeFactory_(today_, portfolios[i]->ids(), scenarioGeneratorData_->getGrid()->valuationDates(), nSamples_));
    }

    // precompute sim dates and close out dates for sticky run (if run is not sticky, the latter vector will be empty)

    std::vector<Date> simDates, stickyCloseOutDates;
    if (scenarioGeneratorData_->withMporStickyDate()) {
        simDates = scenarioGeneratorData_->getGrid()->valuationDates();
        stickyCloseOutDates = scenarioGeneratorData_->getGrid()->closeOutDates();
    } else {
        simDates = scenarioGeneratorData_->getGrid()->dates();
    }

    // build progress indicator consolidating the results from the threads

    auto progressIndicator =
        QuantLib::ext::make_shared<ore::analytics::MultiThreadedProgressIndicator>(this->progressIndicators());

    // create the thread pool with eff_nThreads and queue size = eff_nThreads as well

    // LOG("Create thread pool with " << eff_nThreads);
    // ctpl::thread_pool threadPool(eff_nThreads);

    // create the jobs and push them to the pool

    using resultType = int;
    std::vector<std::future<resultType>> results(eff_nThreads);

    std::vector<std::thread> jobs; // not needed if thread pool is used

    // get obs mode of main thread, so that we can set this mode in the worker threads below

    ore::analytics::ObservationMode::Mode obsMode = ore::analytics::ObservationMode::instance().mode();

    // get includeTodaysCashFlows and includeReferenceDateEvents from main thread to use in the worker threads below
    auto includeTodaysCashFlows = QuantLib::Settings::instance().includeTodaysCashFlows();
    auto localIncRefDateEvents = QuantLib::Settings::instance().includeReferenceDateEvents();

    // set up market and model builder

    auto marketModelBuilder = [this](const QuantLib::ext::shared_ptr<ore::data::Loader>& loader)
        -> std::pair<QuantLib::ext::shared_ptr<ore::data::Market>,
                     QuantLib::ext::shared_ptr<QuantExt::CrossAssetModel>> {
        auto initMarket = QuantLib::ext::make_shared<ore::data::TodaysMarket>(
            today_, todaysMarketParams_, loader, curveConfigs_, true, true, true, referenceData_, false,
            iborFallbackConfig_, false, handlePseudoCurrenciesTodaysMarket_, useAtParCouponsCurves_);
        QuantLib::ext::shared_ptr<ore::data::Market> market = initMarket;
        if (offsetScenario_ != nullptr) {
            QL_REQUIRE(simMarketParams_ != nullptr,
                       "AMC Valuation Engine can not build simMarket without simMarketParam");
            bool continueOnError = true;
            std::string configuration = configurationFinalModel_;
            market = QuantLib::ext::make_shared<ScenarioSimMarket>(
                initMarket, simMarketParams_, configuration, *curveConfigs_, *todaysMarketParams_, continueOnError,
                true, true, false, iborFallbackConfig_, false, offsetScenario_);
        }

        // Need to copy crossAssetModelData_ and use a copy of the correlation quotes. If we don't do this, in 
        // CrossAssetModelBuilder, for each correlation quote handle `cqh` we have marketObserver_->addObservable(cqh). 
        // There is a separate marketObserver_ per thread but the `cqh` is the same quote handle in each of the 
        // different threads. Problems can arise for example when the `cqh` attempts to unregisterObserver.
        // In particular, we can have unregisterObserver called on the same `cqh` from different threads simultaneously
        // and consequently an attempt is made to edit the `observers_` set from multiple threads which is undefined
        // behaviour and can lead to a crash.
        auto camdCopy = ext::make_shared<CrossAssetModelData>(*crossAssetModelData_);
        map<CorrelationKey, Handle<Quote>> corrCopy;
        for (const auto& [key, quoteHandle] : crossAssetModelData_->correlations()) {
            QL_REQUIRE(!quoteHandle.empty(), "AMCValuationEngine::buildCube: empty correlation quote handle "
                "for key (" << key.first << ", " << key.second << ")");
            auto quoteCopy = ext::make_shared<SimpleQuote>(quoteHandle->value());
            corrCopy.emplace(key, Handle<Quote>(quoteCopy));
        }
        camdCopy->setCorrelations(corrCopy);

        ore::data::CrossAssetModelBuilder modelBuilder(
            market, camdCopy, configurationLgmCalibration_, configurationFxCalibration_,
            configurationEqCalibration_, configurationInfCalibration_, configurationCrCalibration_,
            configurationFinalModel_, false, continueOnCalibrationError_, std::string(), "xva/amc cam building", false,
            allowModelFallbacks_);
        return std::make_pair(market, *modelBuilder.model());
    };

    // generate path data and populate asd

    PathData pathData;
    {
        auto [market0, model0] = marketModelBuilder(loader_);
        pathData = getPathData(model0, scenarioGeneratorData_, miniCubes_.front()->samples(), amcPathDataInput_,
                               amcPathDataOutput_);
        populateAsd(model0, market0, scenarioGeneratorData_, miniCubes_.front()->samples(), asd_, aggDataIndices_,
                    aggDataCurrencies_, aggDataNumberCreditStates_, pathData);
    }

    // run amc simulation on multiple threads
    std::vector<std::size_t> cpuIds = getCpuIds(eff_nThreads, "[AMC_MULTITHREADING]");
    for (Size i = 0; i < eff_nThreads; ++i) {

        auto job = [this, &cpuIds, obsMode, includeTodaysCashFlows, localIncRefDateEvents, &portfoliosAsString,
                    &loaders, &simDates, &stickyCloseOutDates, &progressIndicator, &pathData,
                    &marketModelBuilder](int id) -> resultType {

            setThreadCpuAffinity(id, cpuIds, "[AMC_MULTITHREADING]");

            // set thread local singletons

            QuantLib::Settings::instance().evaluationDate() = today_;
            QuantLib::Settings::instance().includeTodaysCashFlows() = includeTodaysCashFlows;
            QuantLib::Settings::instance().includeReferenceDateEvents() = localIncRefDateEvents;
            ore::analytics::ObservationMode::instance().setMode(obsMode);

            LOG("Start thread " << id);

            int rc;

            try {

                auto [market, model] = marketModelBuilder(loaders[id]);

                // build portfolio against init market

                auto portfolio = QuantLib::ext::make_shared<ore::data::Portfolio>();
                portfolio->fromXMLString(portfoliosAsString[id]);

                QuantLib::ext::shared_ptr<EngineData> edCopy = QuantLib::ext::make_shared<EngineData>(*engineData_);
                edCopy->globalParameters()["GenerateAdditionalResults"] = "false";
                edCopy->globalParameters()["RunType"] = "NPV";
                map<MarketContext, string> configurations{{MarketContext::irCalibration, configurationLgmCalibration_},
                                                          {MarketContext::fxCalibration, configurationFxCalibration_},
                                                          {MarketContext::pricing, configurationFinalModel_}};

                auto engineFactory = QuantLib::ext::make_shared<EngineFactory>(
                    edCopy, market, configurations, referenceData_, iborFallbackConfig_,
                    EngineBuilderFactory::instance().generateAmcEngineBuilders(model, simDates, stickyCloseOutDates));

                portfolio->build(engineFactory, "amc-val-engine", true, useAtParCouponsTrades_);

                // run core engine code

                runCoreEngine(portfolio, model, market, scenarioGeneratorData_, miniCubes_[id], progressIndicator,
                              pathData, amcIndividualTrainingInput_, amcIndividualTrainingOutput_);

                // return code 0 = ok

                LOG("Thread " << id << " successfully finished.");

                rc = 0;

            } catch (const std::exception& e) {

                // log error and return code 1 = not ok

                ore::analytics::StructuredAnalyticsErrorMessage("AMC Valuation Engine (multithreaded mode)", "",
                                                                e.what())
                    .log();
                rc = 1;
            }

            // exit

            return rc;
        };

        // results[i] = threadPool.push(job);

        // not needed if thread pool is used
        std::packaged_task<resultType(int)> task(job);
        results[i] = task.get_future();
        std::thread thread(std::move(task), i);
        jobs.emplace_back(std::move(thread));
    }

    // not needed if thread pool is used
    for (auto& t : jobs)
        t.join();

    for (Size i = 0; i < results.size(); ++i) {
        results[i].wait();
    }

    for (Size i = 0; i < results.size(); ++i) {
        QL_REQUIRE(results[i].valid(), "internal error: did not get a valid result");
        int rc = results[i].get();
        QL_REQUIRE(rc == 0, "error: thread " << i << " exited with return code " << rc
                                             << ". Check for structured errors from 'AMCValuationEngine'.");
    }

    // stop the thread pool, wait for unfinished jobs

    // LOG("Stop thread pool");
    // threadPool.stop(true);

    LOG("Finished multi-threaded AMCValuationEngine run, timings: "
        << static_cast<double>(timer.elapsed().wall) / 1.0E9 << "s Wall, "
        << static_cast<double>(timer.elapsed().user) / 1.0E9 << "s User, "
        << static_cast<double>(timer.elapsed().system) / 1.0E9 << "s System.");
}

} // namespace analytics
} // namespace ore

BOOST_CLASS_EXPORT_KEY(ore::analytics::PathData);
BOOST_CLASS_EXPORT_IMPLEMENT(ore::analytics::PathData);
