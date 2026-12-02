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

#include <ored/utilities/correlationmatrix.hpp>

#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/modelparsers.hpp>
#include <ored/utilities/log.hpp>
#include <ql/quotes/derivedquote.hpp>
#include <ql/quotes/simplequote.hpp>
#include <qle/math/kendallrankcorrelation.hpp>

#include <boost/algorithm/string.hpp>

using namespace QuantLib;
using namespace std;

namespace {

string invertFx(const string& ccyPair) {
    QL_REQUIRE(ccyPair.size() == 6, "invertFx: Expected currency pair to be 6 characters but got: " << ccyPair);
    return ccyPair.substr(3, 3) + ccyPair.substr(0, 3);
}

} // namespace

namespace ore {
namespace data {

using QuantExt::CrossAssetModel;

CorrelationKey CorrelationMatrixBuilder::createKey(const RiskFactor& f_1, const RiskFactor& f_2) const {
    QL_REQUIRE(f_1 != f_2, "Correlation factors must be unique: " << f_1 << ".");
    if (f_1 < f_2)
        return make_pair(f_1, f_2);
    else
        return make_pair(f_2, f_1);
}

void CorrelationMatrixBuilder::reset() { corrs_.clear(); }

void CorrelationMatrixBuilder::addCorrelation(const string& factor1, const string& factor2, Real correlation) {
    RiskFactor f_1 = parseRiskFactor(factor1);
    RiskFactor f_2 = parseRiskFactor(factor2);
    addCorrelation(f_1, f_2, Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(correlation)));
}

void CorrelationMatrixBuilder::addCorrelation(const string& factor1, const string& factor2,
                                              const Handle<Quote>& correlation) {
    RiskFactor f_1 = parseRiskFactor(factor1);
    RiskFactor f_2 = parseRiskFactor(factor2);
    addCorrelation(f_1, f_2, correlation);
}

void CorrelationMatrixBuilder::addCorrelation(const RiskFactor& f_1, const RiskFactor& f_2, Real correlation) {
    addCorrelation(f_1, f_2, Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(correlation)));
}

void CorrelationMatrixBuilder::addCorrelation(const RiskFactor& f_1, const RiskFactor& f_2,
                                              const Handle<Quote>& correlation) {

    // Check the factors
    checkFactor(f_1);
    checkFactor(f_2);

    // Store the correlation.
    CorrelationKey ck = createKey(f_1, f_2);
    QL_REQUIRE(correlation->value() >= -1.0 && correlation->value() <= 1.0,
               "Correlation value, " << correlation->value() << ", for key [" << ck.first << "," << ck.second
                                     << "] should be in [-1.0,1.0]");
    corrs_[ck] = correlation;
    DLOG("Added correlation: (" << f_1 << "," << f_2 << ") = " << correlation->value() << ".");
}

Matrix CorrelationMatrixBuilder::correlationMatrix(const vector<string>& ccys) const {
    ProcessInfo pi = createProcessInfo(ccys);
    return correlationMatrix(pi);
}

Matrix CorrelationMatrixBuilder::correlationMatrix(const vector<string>& ccys, const vector<string>& infIndices) const {
    ProcessInfo pi = createProcessInfo(ccys, infIndices);
    return correlationMatrix(pi);
}

Matrix CorrelationMatrixBuilder::correlationMatrix(const vector<string>& ccys, const vector<string>& infIndices,
                                                   const vector<string>& names) const {
    ProcessInfo pi = createProcessInfo(ccys, infIndices, names);
    return correlationMatrix(pi);
}

Matrix CorrelationMatrixBuilder::correlationMatrix(const vector<string>& ccys, const vector<string>& infIndices,
                                                   const vector<string>& names, const vector<string>& equities) const {
    ProcessInfo pi = createProcessInfo(ccys, infIndices, names, equities);
    return correlationMatrix(pi);
}

Matrix CorrelationMatrixBuilder::correlationMatrix(const ProcessInfo& processInfo) const {

    // Get the dimension of the matrix to create and create a list of factors.
    Size dim = 0;
    vector<RiskFactor> factors;
    for (const auto& kv : processInfo) {
        for (const auto& p : kv.second) {
            dim += p.second;
            for (Size i = 0; i < p.second; ++i) {
                factors.push_back({kv.first, p.first, i});
            }
        }
    }

    // Start with the identity matrix
    Matrix corr(dim, dim, 0.0);
    for (Size i = 0; i < dim; i++)
        corr[i][i] = 1.0;

    // Populate all of the off-diagonal elements
    for (Size i = 0; i < dim; ++i) {
        for (Size j = 0; j < i; ++j) {
            corr[i][j] = corr[j][i] = getCorrelation(factors[i], factors[j])->value();
        }
    }

    return corr;
}

Handle<Quote> CorrelationMatrixBuilder::lookup(const string& f1, const string& f2) const {
    RiskFactor f_1 = parseRiskFactor(f1);
    RiskFactor f_2 = parseRiskFactor(f2);
    return getCorrelation(f_1, f_2);
}

Handle<Quote> CorrelationMatrixBuilder::getCorrelation(const RiskFactor& f_1, const RiskFactor& f_2) const {

    // Create key with the correct order for lookup
    CorrelationKey ck = createKey(f_1, f_2);

    // If we have the correlation via direct lookup, return it.
    if (auto it = corrs_.find(ck); it != corrs_.end())
        return it->second;

    // If one or both of the factors are FX, we may still be able to generate a correlation by using the inverse of
    // a provided FX quote. Note that we have FX restricted to 1 factor in this class above.

    typedef DerivedQuote<negate<Real>> InvQuote;

    // If factor 1 is FX
    if (f_1.type == CrossAssetModel::AssetType::FX) {
        RiskFactor if_1{CrossAssetModel::AssetType::FX, invertFx(f_1.name), f_1.index};
        ck = createKey(if_1, f_2);
        auto it = corrs_.find(ck);
        if (it != corrs_.end())
            return Handle<Quote>(QuantLib::ext::make_shared<InvQuote>(it->second, negate<Real>()));
    }

    // If factor 2 is FX
    if (f_2.type == CrossAssetModel::AssetType::FX) {
        RiskFactor if_2{CrossAssetModel::AssetType::FX, invertFx(f_2.name), f_2.index};
        ck = createKey(f_1, if_2);
        auto it = corrs_.find(ck);
        if (it != corrs_.end())
            return Handle<Quote>(QuantLib::ext::make_shared<InvQuote>(it->second, negate<Real>()));
    }

    // If factor 1 and factor 2 are both FX
    if (f_1.type == CrossAssetModel::AssetType::FX && f_2.type == CrossAssetModel::AssetType::FX) {
        RiskFactor if_1{CrossAssetModel::AssetType::FX, invertFx(f_1.name), f_1.index};
        RiskFactor if_2{CrossAssetModel::AssetType::FX, invertFx(f_2.name), f_2.index};
        ck = createKey(if_1, if_2);
        auto it = corrs_.find(ck);
        if (it != corrs_.end())
            return it->second;
    }

    // If we still haven't found anything, return a correlation of 0.
    return Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(0.0));
}

const map<CorrelationKey, Handle<Quote>>& CorrelationMatrixBuilder::correlations() const { return corrs_; }

QuantLib::Matrix CorrelationMatrixBuilder::pearsonCorrelation(const QuantLib::Matrix& mCovariance) {
    // Regular Pearson Correlation
    QL_REQUIRE(mCovariance.columns() == mCovariance.rows(), "Covariance Matrix must be a squared Matrix");
    Size n = mCovariance.rows();
    Matrix mCorrelation(n, n);
    Array stdDevs(n);
    for (Size i = 0; i < n; i++) {
        stdDevs[i] = std::sqrt(mCovariance[i][i]);
    }
    for (Size i = 0; i < n; i++) {
        for (Size j = 0; j < n; j++) {
            mCorrelation[i][j] = mCovariance[i][j] / (stdDevs[i] * stdDevs[j]);
        }
    }
    return mCorrelation;
}

QuantLib::Matrix CorrelationMatrixBuilder::kendallCorrelation(const QuantLib::Matrix& mData) {
    Size row = mData.rows();
    Size col = mData.columns();
    Matrix mCorrelation(row, col);
    for (int i = 0; i < col; i++) {
        mCorrelation[i][i] = 1.0;
        for (int j = 1; j < col; j++) {
            vector<double> colI, colJ;
            for (int k = 0; k < row; k++) {
                colI.push_back(mData[k][i]);
                colJ.push_back(mData[k][j]);
            }
            mCorrelation[i][j] = mCorrelation[j][i] =
                QuantExt::kendallRankCorrelation(colI.begin(), colI.end(), colJ.begin());
        }
    }
    return mCorrelation;
}

} // namespace data
} // namespace ore
