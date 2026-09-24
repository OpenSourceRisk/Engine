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

#include <ored/utilities/dateparsers.hpp>
#include <orea/app/analytics/addbermudanclones.hpp>
#include <ored/portfolio/swaption.hpp>
#include <ored/portfolio/portfolio.hpp>
#include <set>
#include <vector>


using namespace ore::data;
using namespace std::filesystem;

using boost::timer::cpu_timer;
using boost::timer::default_places;
using std::setprecision;

namespace ore {
namespace analytics {


void AddBermudanClones::augmentPortfolio(const QuantLib::ext::shared_ptr<ore::data::Portfolio>& portfolio_) {
    std::set<QuantLib::ext::shared_ptr<ore::data::Trade>> newTrades;

    for (const auto& [id, trade] : portfolio_->trades()) {
        if (trade->tradeType() == "Swaption") {
            QuantLib::ext::shared_ptr<ore::data::Swaption> swaption = QuantLib::ext::dynamic_pointer_cast<ore::data::Swaption>(trade);
            auto optionData = swaption->optionData();
            if (optionData.style() != "Bermudan")
                continue;
            if (optionData.exerciseDates().size() > 1) {
                auto exerciseDates = optionData.exerciseDates();
                exerciseDates.erase(exerciseDates.begin());
                optionData.setExerciseDates(exerciseDates);
                auto exerciseFees = optionData.exerciseFees();
                auto exerciseFeeTypes = optionData.exerciseFeeTypes();
                auto exerciseFeeDates = optionData.exerciseFeeDates();
                auto exerciseFeeCurrencies = optionData.exerciseFeeCurrencies();

                if (exerciseFees.size() > 1) {
                    exerciseFees.erase(exerciseFees.begin());
                    exerciseFeeTypes.erase(exerciseFeeTypes.begin());
                    exerciseFeeDates.erase(exerciseFeeDates.begin());
                    exerciseFeeCurrencies.erase(exerciseFeeCurrencies.begin());
                    optionData.setExerciseFees(exerciseFees);
                    optionData.setExerciseFeeTypes(exerciseFeeTypes);
                    optionData.setExerciseFeeDates(exerciseFeeDates);
                    optionData.setExerciseFeeCurrencies(exerciseFeeCurrencies);
                }

                auto envelope = swaption->envelope();
                auto nextExSkippedSwaption =
                    QuantLib::ext::make_shared<ore::data::Swaption>(envelope, optionData, swaption->legData());
                nextExSkippedSwaption->id() = swaption->id() + "_Hyp_ExNextExDate";
                newTrades.insert(nextExSkippedSwaption);

                auto nextExDate = parseDate(optionData.exerciseDates()[0]);
                auto legData = swaption->legData();
                auto newLegData = vector<LegData>{};
                for (int i = 0; i < legData.size(); i++) {
                    auto& leg = legData[i];
                    auto& schedule = leg.schedule();
                    if (schedule.dates().size() > 0) {

                        auto dates = schedule.dates()[0].dates();
                        while (parseDate(dates[0]) < nextExDate)
                            dates.erase(dates.begin());
                        auto newDates = ScheduleDates(schedule.dates()[0].calendar(), schedule.dates()[0].convention(),
                                                      schedule.dates()[0].tenor(), dates);
                        schedule.modifyDates()[0] = newDates;
                    }
                    if (schedule.rules().size() > 0) {
                        auto rules = schedule.rules()[0];
                        auto datesFromRules = makeSchedule(rules).dates();

                        while (datesFromRules[0] < nextExDate)
                            datesFromRules.erase(datesFromRules.begin());
                        auto stringDates = vector<string>{};
                        for (auto date : datesFromRules) {
                            stringDates.push_back(to_string(date));
                        }
                        schedule.modifyRules().clear();
                        schedule.addDates(
                            ScheduleDates(rules.calendar(), rules.convention(), rules.tenor(), stringDates));
                    }
                    leg.schedule() = schedule;
                    newLegData.push_back(leg);
                }

                QuantLib::ext::shared_ptr<ore::data::Swap> underlyingSwap = QuantLib::ext::make_shared<ore::data::Swap>(envelope, newLegData);
                underlyingSwap->id() = swaption->id() + "_Hyp_Underlying";
                newTrades.insert(underlyingSwap);
            }
        }

    }

    for (auto const& t : newTrades)
        portfolio_->add(t);
}


} // namespace analytics
} // namespace ore