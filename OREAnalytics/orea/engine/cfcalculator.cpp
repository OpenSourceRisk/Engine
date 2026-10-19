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

#include <orea/engine/cfcalculator.hpp>

#include <ored/marketdata/market.hpp>
#include <ored/portfolio/cashflowutils.hpp>
#include <ored/portfolio/optionwrapper.hpp>
#include <ored/portfolio/trade.hpp>
#include <ored/utilities/log.hpp>

namespace ore {
namespace analytics {

void SimpleCfCalculator::init(const QuantLib::ext::shared_ptr<Portfolio>& portfolio,
                              const QuantLib::ext::shared_ptr<SimMarket>& simMarket) {
    DLOG("init CfCalculator");
}

void SimpleCfCalculator::initScenario() {}

void SimpleCfCalculator::calculate(const QuantLib::ext::shared_ptr<Trade>& trade, Size tradeIndex,
                                   const QuantLib::ext::shared_ptr<SimMarket>& simMarket,
                                   QuantLib::ext::shared_ptr<CashflowCube>& outputCube, const Date& date,
                                   Size dateIndex, Size sample) {

    Date d0 = dateIndex == 0 ? simMarket->asofDate() : outputCube->dates()[dateIndex - 1];
    CashflowWindow window(d0, date);

    for (const auto& cashflow :
         trade->cashflows(std::string(), simMarket, Market::defaultConfiguration, true, &window,
                          CashflowDataMode::Core)) {
        outputCube->set(CashflowCube::Flow(cashflow.currency, cashflow.amount),
                        outputCube->index(trade->envelope().nettingSetId()), outputCube->index(cashflow.payDate),
                        sample);
    }
}

void SimpleCfCalculator::calculateT0(const QuantLib::ext::shared_ptr<Trade>& trade, Size tradeIndex,
                                     const QuantLib::ext::shared_ptr<SimMarket>& simMarket,
                                     QuantLib::ext::shared_ptr<CashflowCube>& outputCube) {}

} // namespace analytics
} // namespace ore
