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

#include <orea/scenario/csvscenariogenerator.hpp>
#include <orea/scenario/scenarioreader.hpp>

#include <ored/utilities/csvfilereader.hpp>

using QuantLib::Size;

namespace ore {
namespace analytics {

CSVScenarioGenerator::CSVScenarioGenerator(const std::string& filename,
                                           const QuantLib::ext::shared_ptr<ScenarioFactory> scenarioFactory,
                                           const char sep)
    : filename_(filename), scenarioFactory_(scenarioFactory), sep_(sep) {
    init();
}

QuantLib::ext::shared_ptr<Scenario> CSVScenarioGenerator::next(const Date& d) {
    QL_REQUIRE(scenarioCsvReader_->next(), "unexpected end of scenario file " << filename_);
    auto s = scenarioCsvReader_->scenario();
    QL_REQUIRE(s->asof() == d, "Incompatible date " << s->asof() << " in " << filename_);
    return s;
}

void CSVScenarioGenerator::reset() { init(); }

void CSVScenarioGenerator::init() {
    scenarioCsvReader_ = QuantLib::ext::make_shared<ScenarioCSVReader>(
        QuantLib::ext::make_shared<ore::data::CSVFileReader>(filename_, true, std::string(1, sep_)), scenarioFactory_);
}

} // namespace analytics
} // namespace ore
