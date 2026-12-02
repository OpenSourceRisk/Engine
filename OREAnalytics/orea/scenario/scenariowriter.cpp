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

#include <orea/scenario/scenariowriter.hpp>
#include <ored/utilities/to_string.hpp>

using ore::data::to_string;

namespace ore {
namespace analytics {

ScenarioWriter::ScenarioWriter(const QuantLib::ext::shared_ptr<ScenarioGenerator>& src, const std::string& filename,
                               const char sep, const string& filemode, const std::vector<RiskFactorKey>& headerKeys,
                               const bool writeDuplicateDates, const int precision,
                               const std::vector<RiskFactorKey::KeyType>& filterKeyTypes)
    : src_(src), fp_(nullptr), i_(0), sep_(sep), headerKeys_(headerKeys), writeDuplicateDates_(writeDuplicateDates),
      precision_(precision), filterKeyTypes_(filterKeyTypes) {
    open(filename, filemode);
}

ScenarioWriter::ScenarioWriter(const std::string& filename, const char sep, const string& filemode,
                               const std::vector<RiskFactorKey>& headerKeys, const bool writeDuplicateDates,
                               const int precision, const std::vector<RiskFactorKey::KeyType>& filterKeyTypes)
    : fp_(nullptr), i_(0), sep_(sep), headerKeys_(headerKeys), writeDuplicateDates_(writeDuplicateDates),
      precision_(precision), filterKeyTypes_(filterKeyTypes) {
    open(filename, filemode);
}

ScenarioWriter::ScenarioWriter(const QuantLib::ext::shared_ptr<ScenarioGenerator>& src,
                               QuantLib::ext::shared_ptr<ore::data::Report> report,
                               const std::vector<RiskFactorKey>& headerKeys, const bool writeDuplicateDates,
                               const int precision, const std::vector<RiskFactorKey::KeyType>& filterKeyTypes)
    : src_(src), report_(report), fp_(nullptr), i_(0), sep_(','), headerKeys_(headerKeys),
      writeDuplicateDates_(writeDuplicateDates), precision_(precision), filterKeyTypes_(filterKeyTypes) {}

void ScenarioWriter::open(const std::string& filename, const std::string& filemode) {
    fp_ = fopen(filename.c_str(), filemode.c_str());
    QL_REQUIRE(fp_, "Error opening file " << filename << " for scenarios");
}

ScenarioWriter::~ScenarioWriter() { close(); }

void ScenarioWriter::reset() {
    if (src_)
        src_->reset();
    close();
    writtenDates_.clear();
    writtenDatesScenario_ = 0;
    keysHash_ = 0;
    i_ = 0;
}

void ScenarioWriter::close() {
    if (fp_) {
        fclose(fp_);
        fp_ = nullptr;
    }
    if (report_)
        report_->end();
}

QuantLib::ext::shared_ptr<Scenario> ScenarioWriter::next(const Date& d) {
    QL_REQUIRE(src_, "No ScenarioGenerator found.");
    QuantLib::ext::shared_ptr<Scenario> s = src_->next(d);
    writeScenario(s, i_ == 0);
    return s;
}

void ScenarioWriter::writeScenario(const QuantLib::ext::shared_ptr<Scenario>& s, const bool writeHeader) {
    const Date& d = s->asof();

    if (writeHeader)
        firstDate_ = d;

    if (d == firstDate_)
        ++i_;

    if (!writeDuplicateDates_) {
        if (i_ != writtenDatesScenario_) {
            writtenDates_.clear();
            writtenDatesScenario_ = i_;
        }
        if (writtenDates_.find(d) != writtenDates_.end())
            return;
        writtenDates_.insert(d);
    }

    if (keysHash_ == 0 || keysHash_ != s->keysHash()) {
        // take a copy of the keys here to ensure the order is preserved
        keys_ = s->keys();
        std::sort(keys_.begin(), keys_.end());
        keysHash_ = s->keysHash();
    }

    if (!filterKeyTypes_.empty()) {
        if (!headerKeys_.empty()) {
            headerKeys_.erase(std::remove_if(headerKeys_.begin(), headerKeys_.end(),
                                             [&filterKeyTypes = filterKeyTypes_](const RiskFactorKey& k) {
                                                 return std::find(filterKeyTypes.begin(), filterKeyTypes.end(),
                                                                  k.keytype) == filterKeyTypes.end();
                                             }),
                              headerKeys_.end());
        }
        if (!keys_.empty()){
            keys_.erase(std::remove_if(keys_.begin(), keys_.end(),
                                       [&filterKeyTypes = filterKeyTypes_](const RiskFactorKey& k) {
                                           return std::find(filterKeyTypes.begin(), filterKeyTypes.end(), k.keytype) ==
                                                  filterKeyTypes.end();
                                       }),
                        keys_.end());   

        }
        WLOG("Finished filtering out risk factory keys.");
        if (keys_.empty()){
            WLOG("No keys left after filtering.");
            return;
        }
    }

    if (fp_) {
        if (writeHeader) {
            QL_REQUIRE(keys_.size() > 0, "No keys in scenario");
            fprintf(fp_, "Date%cScenario%cNumeraire%cLogdqdp%c%s", sep_, sep_, sep_, sep_, to_string(keys_[0]).c_str());
            for (Size i = 1; i < keys_.size(); i++)
                fprintf(fp_, "%c%s", sep_, to_string(keys_[i]).c_str());
            fprintf(fp_, "\n");
        }

        fprintf(fp_, "%s%c%s%c%.*f%c%.*f", to_string(d).c_str(), sep_,
                s->label().empty() ? to_string(i_).c_str() : s->label().c_str(), sep_, precision_,
                s->getNumeraireRatio(), sep_, precision_, s->getLogdqdp());
        for (auto k : keys_)
            fprintf(fp_, "%c%.8f", sep_, s->get(k));
        fprintf(fp_, "\n");
        fflush(fp_);
    }

    if (report_) {
        if (writeHeader) {
            QL_REQUIRE(keys_.size() > 0, "No keys in scenario");
            if (headerKeys_.empty())
                headerKeys_ = keys_;
            report_->addColumn("Date", string());
            report_->addColumn("Scenario", string());
            report_->addColumn("Numeraire", double(), precision_);
            report_->addColumn("Logdqdp", double(), precision_);
            for (Size i = 0; i < headerKeys_.size(); i++) 
                 report_->addColumn(to_string(headerKeys_[i]), double(), precision_);   
        }

        report_->next();
        report_->add(to_string(d));
        report_->add(s->label().empty() ? to_string(i_) : s->label());
        report_->add(s->getNumeraireRatio());
        report_->add(s->getLogdqdp());
        for (auto k : headerKeys_) {
            if (s->has(k))
                report_->add(s->get(k));
            else
                report_->add(QuantLib::Null<QuantLib::Real>());
        }
    }
}

} // namespace analytics
} // namespace ore
