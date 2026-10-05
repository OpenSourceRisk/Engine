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

/*! \file ored/utilities/correlationmatrix.hpp
    \brief configuration class for building correlation matrices
    \ingroup utilities
*/

#pragma once

#include <qle/models/crossassetmodel.hpp>

namespace ore {
namespace data {

/*! Struct for holding information on a factor in the correlation matrix. For example <code>{ IR, "EUR", 0 }</code>
    is the first factor in the EUR interest rate process.
*/
struct RiskFactor {
    QuantExt::CrossAssetModel::AssetType type;
    std::string name;
    QuantLib::Size index = 0;
};

//! \name Compare <code>RiskFactor</code>s.
//@{
bool operator<(const RiskFactor& lhs, const RiskFactor& rhs);
bool operator==(const RiskFactor& lhs, const RiskFactor& rhs);
bool operator!=(const RiskFactor& lhs, const RiskFactor& rhs);
//@}

//! Allow <code>RiskFactor</code>s to be written.
std::ostream& operator<<(std::ostream& out, const RiskFactor& f);

/*! Parse a correlation factor \p name. For example, a \p name like \c IR:EUR is parsed to a \c RiskFactor with
    \c type, \c name and \c index set to \c IR, \c EUR and \c 0 respectively. Note that the name is of the form
    \c type:name and the index is always set to 0 initially. The actual index is set separately.
*/
RiskFactor parseRiskFactor(const std::string& name, const char separator = ':');

/*! Base class for risk factor based builders (correlation and market price of risk builders */
class RiskFactorBasedBuilder {
public:
    /*! The ProcessInfo map uses the CrossAssetModel asset type as the outer map key and therefore has the correct
      ordering i.e. IR, FX, etc. For each CrossAssetModel asset type, there is a vector of pairs where the first element
      in the pair is the name of the factor being modeled and the second element in the pair is the number of factors
      used in modeling the name. In most cases, the number of factors is 1. The first element in the vector for asset
      type IR is assumed to be the base currency. */
    typedef std::map<QuantExt::CrossAssetModel::AssetType, std::vector<std::pair<std::string, QuantLib::Size>>>
        ProcessInfo;

protected:
    /*! Create the process information for each of the factors. Legacy method where each process is assumed to be
        driven by one factor. Used to support the legacy \c correlationMatrix methods above that accept vectors of
        strings.
    */
    ProcessInfo createProcessInfo(const std::vector<std::string>& ccys,
                                  const std::vector<std::string>& inflationIndices = {},
                                  const std::vector<std::string>& creditNames = {},
                                  const std::vector<std::string>& equityNames = {}) const;

    //! Perform some basic checks on the factor names.
    void checkFactor(const RiskFactor& f) const;
};

} // namespace data
} // namespace ore
