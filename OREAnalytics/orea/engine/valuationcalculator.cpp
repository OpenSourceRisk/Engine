/*
 Copyright (C) 2016 Quaternion Risk Management Ltd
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

/*! \file engine/valuationcalculator.hpp
    \brief The cube valuation calculator interface
    \ingroup simulation
*/

#include <orea/engine/valuationcalculator.hpp>

#include <ored/marketdata/market.hpp>
#include <ored/portfolio/optionwrapper.hpp>
#include <ored/portfolio/trade.hpp>
#include <ored/utilities/log.hpp>
#include <ored/portfolio/cashflowutils.hpp>

namespace ore {
namespace analytics {

void NPVCalculator::init(const QuantLib::ext::shared_ptr<Portfolio>& portfolio, const QuantLib::ext::shared_ptr<SimMarket>& simMarket) {
    DLOG("init NPVCalculator");
    tradeCcyIndex_.resize(portfolio->size());
    std::set<std::string> ccys;
    for (auto const& [tradeId, trade] : portfolio->trades())
        ccys.insert(trade->npvCurrency());
    
    size_t i = 0;
    for (auto const& [tradeId, trade] : portfolio->trades()) {
        tradeCcyIndex_[i] = std::distance(ccys.begin(), ccys.find(trade->npvCurrency()));
        i++;
    }
    
    ccyQuotes_.resize(ccys.size());
    for (Size i = 0; i < ccys.size(); ++i)
        ccyQuotes_[i] = laxFxConversion_ ? (simMarket->fxSpot(*std::next(ccys.begin(), i) + baseCcyCode_))
                                         : (simMarket->fxRate(*std::next(ccys.begin(), i) + baseCcyCode_));
    fxRates_.resize(ccys.size());
}

void NPVCalculator::initScenario() {
    for (Size i = 0; i < ccyQuotes_.size(); ++i)
        fxRates_[i] = ccyQuotes_[i]->value();
}

void NPVCalculator::calculate(const QuantLib::ext::shared_ptr<Trade>& trade, Size tradeIndex,
                              const QuantLib::ext::shared_ptr<SimMarket>& simMarket, QuantLib::ext::shared_ptr<NPVCube>& outputCube,
                              QuantLib::ext::shared_ptr<NPVCube>& outputCubeNettingSet, const Date& date, Size dateIndex,
                              Size sample, bool isCloseOut) {
    if (!isCloseOut) {
        Real flows = 0.0;
        if (includeAggregateFlows_) {
            Date d0 = dateIndex == 0 ? simMarket->asofDate() : outputCube->dates()[dateIndex - 1];
            CashflowWindow window(d0, date);
            flows = getAggregateTradeFlows(
                        trade->instrument()->cashflows(
                            baseCcyCode_, simMarket, Market::defaultConfiguration, true, &window,
                            CashflowDataMode::Core, trade->npvCurrency(),
                            trade->envelope().additionalField("discount_curve", false)),
                        simMarket, Market::defaultConfiguration, baseCcyCode_) /
                    simMarket->numeraireRatio();
        }
        outputCube->set(npv(tradeIndex, trade, simMarket) + flows, tradeIndex, dateIndex, sample, index_);
    }
}

void NPVCalculator::calculateT0(const QuantLib::ext::shared_ptr<Trade>& trade, Size tradeIndex,
                                const QuantLib::ext::shared_ptr<SimMarket>& simMarket, QuantLib::ext::shared_ptr<NPVCube>& outputCube,
                                QuantLib::ext::shared_ptr<NPVCube>& outputCubeNettingSet) {
    outputCube->setT0(npv(tradeIndex, trade, simMarket), tradeIndex, index_);
}

Real NPVCalculator::npv(Size tradeIndex, const QuantLib::ext::shared_ptr<Trade>& trade,
                        const QuantLib::ext::shared_ptr<SimMarket>& simMarket) {
    return trade->instrument()->NPV() * fxRates_[tradeCcyIndex_[tradeIndex]] / simMarket->numeraireRatio();
}

Real ExerciseCalculator::npv(Size tradeIndex, const QuantLib::ext::shared_ptr<Trade>& trade,
			       const QuantLib::ext::shared_ptr<SimMarket>& simMarket) {
    auto optionWrapper = QuantLib::ext::dynamic_pointer_cast<OptionWrapper>(trade->instrument());    
    if (!optionWrapper || !optionWrapper->isOption() || !optionWrapper->isExercised())
        return QuantLib::Null<Real>();
    
    Date today = Settings::instance().evaluationDate();
    if (optionWrapper->exerciseDate() != today)
        return QuantLib::Null<Real>();
      
    Real exerciseValue = optionWrapper->cachedExerciseValue();
    Real fx = fxRates_[tradeCcyIndex_[tradeIndex]];
    Real numeraire = simMarket->numeraireRatio();

    return exerciseValue * fx / numeraire;
}

void NpvCubeCashflowCalculator::calculate(const QuantLib::ext::shared_ptr<Trade>& trade, Size tradeIndex,
                                   const QuantLib::ext::shared_ptr<SimMarket>& simMarket,
                                   QuantLib::ext::shared_ptr<NPVCube>& outputCube,
                                   QuantLib::ext::shared_ptr<NPVCube>& outputCubeNettingSet, const Date& date, Size dateIndex,
                                   Size sample, bool isCloseOut) {
    if (isCloseOut)
        return;

    Real netPositiveFlow = 0;
    Real netNegativeFlow = 0;

    QL_REQUIRE(dateGrid_->valuationDates()[dateIndex] == date, "Date mixup, date is " << date << " but grid index is "
                                                                             << dateIndex << ", grid(dateIndex) is "
                                                                             << dateGrid_->dates()[dateIndex]);
    // Date startDate = dateIndex == 0 ? t0Date_ : dateGrid_->dates()[dateIndex - 1];
    Date startDate = date;
    Date endDate = date == dateGrid_->dates().back() ? date : dateGrid_->dates()[dateIndex + 1];

    bool isOption = trade->instrument()->isOption();
    bool isExercised = false;
    bool isPhysical = false;
    Real longShort = 1.0;
    if (isOption) {
        QuantLib::ext::shared_ptr<data::OptionWrapper> wrapper =
            QuantLib::ext::dynamic_pointer_cast<data::OptionWrapper>(trade->instrument());
        isExercised = wrapper->isExercised();
        longShort = wrapper->isLong() ? 1.0 : -1.0;
        isPhysical = wrapper->isPhysicalDelivery();
    }

    try {
        if (!isOption || (isExercised && isPhysical)) {
            auto cashflows = trade->instrument()->cashflows(
                baseCcyCode_, simMarket, Market::defaultConfiguration, false, nullptr, CashflowDataMode::Report,
                trade->npvCurrency(), trade->envelope().additionalField("discount_curve", false));
            for (const auto& cf : cashflows) {
                // Take flows in (t, t+1]
                if (startDate < cf.payDate && cf.payDate <= endDate) {
                    if (cf.baseAmount == Null<Real>())
                        continue;
                    Real flow = cf.baseAmount * longShort;
                    if (flow > 0)
                        netPositiveFlow += flow;
                    else
                        netNegativeFlow += flow;
                }
            }
        }
    } catch (std::exception& e) {
        ALOG("Failed to calculate cashflows for trade " << trade->id() << " : " << e.what());
        netPositiveFlow = 0;
        netNegativeFlow = 0;
    } catch (...) {
        ALOG("Failed to calculate cashflows for trade " << trade->id() << " : Unhandled Exception");
        netPositiveFlow = 0;
        netNegativeFlow = 0;
    }

    Real numeraire = simMarket->numeraireRatio();

    outputCube->set(netPositiveFlow / numeraire, tradeIndex, dateIndex, sample, index_);
    outputCube->set(netNegativeFlow / numeraire, tradeIndex, dateIndex, sample, index_+1);
}

void NPVCalculatorFXT0::init(const QuantLib::ext::shared_ptr<Portfolio>& portfolio,
                             const QuantLib::ext::shared_ptr<SimMarket>& simMarket) {
    DLOG("init NPVCalculatorFXT0");
    tradeCcyIndex_.resize(portfolio->size());
    std::set<std::string> ccys;
    for (auto const& [tradeId, trade]: portfolio->trades())
        ccys.insert(trade->npvCurrency());
    size_t i = 0;
    for (auto const& [tradeId, trade] : portfolio->trades()){
        tradeCcyIndex_[i] = std::distance(ccys.begin(), ccys.find(trade->npvCurrency()));
        i++;
    }
    fxRates_.resize(ccys.size());
    for (Size i = 0; i < ccys.size(); ++i)
        fxRates_[i] = laxFxConversion_ ? t0Market_->fxSpot(*std::next(ccys.begin(), i) + baseCcyCode_)->value()
                                       : t0Market_->fxRate(*std::next(ccys.begin(), i) + baseCcyCode_)->value();
}

void NPVCalculatorFXT0::calculate(const QuantLib::ext::shared_ptr<Trade>& trade, Size tradeIndex,
                                  const QuantLib::ext::shared_ptr<SimMarket>& simMarket, QuantLib::ext::shared_ptr<NPVCube>& outputCube,
                                  QuantLib::ext::shared_ptr<NPVCube>& outputCubeNettingSet, const Date& date, Size dateIndex,
                                  Size sample, bool isCloseOut) {
    if (!isCloseOut) {
        Real flows = 0.0;
        if (includeAggregateFlows_) {
            Date d0 = dateIndex == 0 ? simMarket->asofDate() : outputCube->dates()[dateIndex - 1];
            CashflowWindow window(d0, date);
            flows = getAggregateTradeFlows(
                        trade->instrument()->cashflows(
                            baseCcyCode_, simMarket, Market::defaultConfiguration, false, &window,
                            CashflowDataMode::Core, trade->npvCurrency(),
                            trade->envelope().additionalField("discount_curve", false)),
                        t0Market_, Market::defaultConfiguration, baseCcyCode_) /
                    simMarket->numeraireRatio();
        }
        outputCube->set(npv(tradeIndex, trade, simMarket) + flows / simMarket->numeraireRatio(), tradeIndex, dateIndex,
                        sample, index_);
    }
}

void NPVCalculatorFXT0::calculateT0(const QuantLib::ext::shared_ptr<Trade>& trade, Size tradeIndex,
                                    const QuantLib::ext::shared_ptr<SimMarket>& simMarket,
                                    QuantLib::ext::shared_ptr<NPVCube>& outputCube,
                                    QuantLib::ext::shared_ptr<NPVCube>& outputCubeNettingSet) {
    outputCube->setT0(npv(tradeIndex, trade, simMarket), tradeIndex, index_);
}

Real NPVCalculatorFXT0::npv(Size tradeIndex, const QuantLib::ext::shared_ptr<Trade>& trade,
                            const QuantLib::ext::shared_ptr<SimMarket>& simMarket) {
    Real npv = trade->instrument()->NPV();
    if (close_enough(npv, 0.0))
        return npv;
    Real fx = fxRates_[tradeCcyIndex_[tradeIndex]];
    Real numeraire = simMarket->numeraireRatio();
    return npv * fx / numeraire;
}

void CashflowReportCalculator::calculate(const QuantLib::ext::shared_ptr<Trade>& trade, Size tradeIndex,
                                         const QuantLib::ext::shared_ptr<SimMarket>& simMarket,
                                         QuantLib::ext::shared_ptr<NPVCube>& outputCube,
                                         QuantLib::ext::shared_ptr<NPVCube>& outputCubeNettingSet, const Date& date,
                                         Size dateIndex, Size sample, bool isCloseOut) {
    QL_REQUIRE(dateIndex == 0, "CashflowReportCalculator::calculate(): date ("
                                   << dateIndex << ") not allowed for this calculator. Expected 0.");
    cashflowCube_[tradeIndex][sample + 1] =
        trade->instrument()->cashflows(baseCcyCode_, simMarket, Market::defaultConfiguration, includePastCashflows_,
                                      nullptr, CashflowDataMode::Report, trade->npvCurrency(),
                                      trade->envelope().additionalField("discount_curve", false));
}

void CashflowReportCalculator::calculateT0(const QuantLib::ext::shared_ptr<Trade>& trade, Size tradeIndex,
                                           const QuantLib::ext::shared_ptr<SimMarket>& simMarket,
                                           QuantLib::ext::shared_ptr<NPVCube>& outputCube,
                                           QuantLib::ext::shared_ptr<NPVCube>& outputCubeNettingSet) {
    cashflowCube_[tradeIndex][0] =
        trade->instrument()->cashflows(baseCcyCode_, simMarket, Market::defaultConfiguration, includePastCashflows_,
                                      nullptr, CashflowDataMode::Report, trade->npvCurrency(),
                                      trade->envelope().additionalField("discount_curve", false));
}

} // namespace analytics
} // namespace ore
