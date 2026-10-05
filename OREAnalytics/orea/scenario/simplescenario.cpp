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

#include <orea/scenario/scenarioutilities.hpp>
#include <orea/scenario/simplescenario.hpp>

#include <ored/utilities/log.hpp>

#include <ql/errors.hpp>
#include <ql/utilities/null.hpp>

#include <boost/make_shared.hpp>

namespace ore {
namespace analytics {

void SimpleScenario::SharedData::refreshKeysHash() {
    keysHash = std::accumulate(keys.begin(), keys.end(), 0, [](std::size_t h, const RiskFactorKey& key) {
        boost::hash_combine(h, key);
        return h;
    });
}

SimpleScenario::SimpleScenario(QuantLib::Date asof, const std::string& label, QuantLib::Real numeraireRatio,
                               QuantLib::Real logdqdp, const QuantLib::ext::shared_ptr<SharedData>& sharedData)
    : sharedData_(sharedData == nullptr ? QuantLib::ext::make_shared<SharedData>() : sharedData), asof_(asof),
      label_(label), numeraireRatio_(numeraireRatio), logdqdp_(logdqdp) {
    data_.resize(sharedData_->keys.size(), QuantLib::Null<QuantLib::Real>());
}

bool SimpleScenario::has(const RiskFactorKey& key) const {
    return sharedData_->keyIndex.find(key) != sharedData_->keyIndex.end();
}

void SimpleScenario::add(const RiskFactorKey& key, QuantLib::Real value) {
    QuantLib::Size dataIndex;
    if (auto i = sharedData_->keyIndex.find(key); i != sharedData_->keyIndex.end()) {
        dataIndex = i->second;
    } else {
        dataIndex = sharedData_->keyIndex[key] = sharedData_->keys.size();
        sharedData_->keys.push_back(key);
        boost::hash_combine(sharedData_->keysHash, key);
    }

    if (data_.size() <= dataIndex)
        data_.resize(dataIndex + 1, QuantLib::Null<QuantLib::Real>());

    data_[dataIndex] = value;
}

QuantLib::Real SimpleScenario::get(const RiskFactorKey& key) const {
    auto i = sharedData_->keyIndex.find(key);
    QL_REQUIRE(i != sharedData_->keyIndex.end(), "SimpleScenario does not provide data for key " << key);
    return isAbsolute() ? sanitizeScenarioValue(key.keytype, isPar(key.keytype, key.name), data_[i->second])
        : data_[i->second];
}

Size SimpleScenario::getIndex(const RiskFactorKey& key) const {
    auto i = sharedData_->keyIndex.find(key);
    QL_REQUIRE(i != sharedData_->keyIndex.end(), "SimpleScenario does not provide data for key " << key);
    return i->second;
}

Real SimpleScenario::get(const Size index) const {
    const auto& key = sharedData_->keys[index];
    return isAbsolute() ? sanitizeScenarioValue(key.keytype, isPar(key.keytype, key.name), data_[index]) : data_[index];
}

void SimpleScenario::add(const Size index, QuantLib::Real value) {
    data_[index] = value;
}

QuantLib::ext::shared_ptr<Scenario> SimpleScenario::clone() const {
    return QuantLib::ext::make_shared<SimpleScenario>(*this);
}

void SimpleScenario::setAbsolute(const bool isAbsolute) { isAbsolute_ = isAbsolute; }

void SimpleScenario::setCoordinates(const RiskFactorKey::KeyType type, const std::string& name,
                                    const std::vector<std::vector<QuantLib::Real>>& coordinates) {
    sharedData_->coordinates[std::make_pair(type, name)] = coordinates;
}

bool SimpleScenario::isPar(RiskFactorKey::KeyType rfType, const string& rfName) const {
    // Recall the meaning of a RiskFactorKey (with index 0) being in parOverrides_. It means that the par / non-par
    // interpretation of the value(s) for that RiskFactorKey is the opposite of the scenario-wide default.
    //
    // global isPar_ | override? | effective
    // =====================================
    // false         | false     | false
    // false         | true      | true
    // true          | false     | true
    // true          | true      | false
    return isPar_ != parOverrides_.contains(RiskFactorKey{rfType, rfName});
}

void SimpleScenario::setPar(RiskFactorKey::KeyType rfType, const string& rfName, bool isPar) {
    RiskFactorKey rfKey{rfType, rfName};
    if (isPar != isPar_)
        parOverrides_.insert(rfKey);
    else
        parOverrides_.erase(rfKey);
}

} // namespace analytics
} // namespace ore
