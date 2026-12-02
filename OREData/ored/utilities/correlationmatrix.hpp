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

#include <ored/utilities/riskfactorbasedbuilder.hpp>

#include <ql/math/matrix.hpp>
#include <ql/quote.hpp>

#include <map>

namespace ore {
namespace data {

/*! The key for storing the correlation data is the pair of factors.
 */
typedef std::pair<RiskFactor, RiskFactor> CorrelationKey;

/*! Correlation matrix builder class

    Can be loaded with sets of individual correlations as pairs and will build a required correlation matrix.

    \ingroup utilities
*/
class CorrelationMatrixBuilder : public RiskFactorBasedBuilder {
public:
    //! Clear all data
    void reset();

    //! \name Add Correlations
    //@{
    /*! Method to add a correlation between \p factor1 and \p factor2. The factor string is of the form
        \c type:name and it is assumed that the factor belongs to a process driven by one factor. For example,
        \c IR:EUR would refer to the single factor driving the EUR interest rate process.

        For processes driven by more than one factor, use the \c addCorrelation methods below that take a
        \c RiskFactor.
    */
    void addCorrelation(const std::string& factor1, const std::string& factor2, QuantLib::Real correlation);

    //! \copydoc CorrelationMatrixBuilder::addCorrelation(const std::string&,const std::string&,QuantLib::Real)
    void addCorrelation(const std::string& factor1, const std::string& factor2,
                        const QuantLib::Handle<QuantLib::Quote>& correlation);

    //! Add correlation between factor \p f_1 and \p f_2.
    void addCorrelation(const RiskFactor& f_1, const RiskFactor& f_2, QuantLib::Real correlation);

    //! Add correlation quote between factor \p f_1 and \p f_2.
    void addCorrelation(const RiskFactor& f_1, const RiskFactor& f_2,
                        const QuantLib::Handle<QuantLib::Quote>& correlation);
    //@}

    //! \name Correlation Matrix
    /*! For any of the correlation matrices returned below, if it is asked for a correlation between two factors
        that has not been added to the matrix builder, it will return 0.0 and not raise an exception.
    */
    //@{
    /*! Return a \f$2n-1\f$ square matrix for an IR/FX model, where \f$n\f$ is the number of currencies in the
        \p ccys argument. This assumes that \c ccys[0] is the base currency.
    */
    QuantLib::Matrix correlationMatrix(const std::vector<std::string>& ccys) const;

    /*! Return a \f$2n-1+m\f$ square matrix for an IR/FX/INF model, where \f$n\f$ is the number of currencies in the
        \p ccys argument and \f$m\f$ is the number of inflation indices in the \p infIndices argument. This assumes
        that \c ccys[0] is the base currency.
    */
    QuantLib::Matrix correlationMatrix(const std::vector<std::string>& ccys,
                                       const std::vector<std::string>& infIndices) const;

    /*! Return a \f$2n-1+m+k\f$ square matrix for an IR/FX/INF/CR model, where \f$n\f$ is the number of currencies in
        the \p ccys argument, \f$m\f$ is the number of inflation indices in the \p infIndices argument and \f$k\f$ is
        the number of credit names in the \p names argument. This assumes that \c ccys[0] is the base currency.
    */
    QuantLib::Matrix correlationMatrix(const std::vector<std::string>& ccys, const std::vector<std::string>& infIndices,
                                       const std::vector<std::string>& names) const;

    /*! Return a \f$2n-1+m+k+p\f$ square matrix for an IR/FX/INF/CR/EQ model, where \f$n\f$ is the number of
        currencies in the \p ccys argument, \f$m\f$ is the number of inflation indices in the \p infIndices argument,
        \f$k\f$ is the number of credit names in the \p names argument and \f$p\f$ is the number of equity names in
        the \p equities argument. This assumes that \c ccys[0] is the base currency.
    */
    QuantLib::Matrix correlationMatrix(const std::vector<std::string>& ccys, const std::vector<std::string>& infIndices,
                                       const std::vector<std::string>& names,
                                       const std::vector<std::string>& equities) const;

    // TODO: Add commodity

    /*! Build the correlation matrix according to the information provided in \p processInfo. */
    QuantLib::Matrix correlationMatrix(const ProcessInfo& processInfo) const;
    //@}

    //! Get the correlation between two factors
    QuantLib::Handle<QuantLib::Quote> lookup(const std::string& f1, const std::string& f2) const;

    //! Get the correlation between the factor \p f_1 and \p f_2.
    QuantLib::Handle<QuantLib::Quote> getCorrelation(const RiskFactor& f_1, const RiskFactor& f_2) const;

    //! Get the raw correlation data
    const std::map<CorrelationKey, QuantLib::Handle<QuantLib::Quote>>& correlations() const;

    static QuantLib::Matrix pearsonCorrelation(const QuantLib::Matrix& mCovariance);
    static QuantLib::Matrix kendallCorrelation(const QuantLib::Matrix& data);

private:
    /*! The pair of factors used as the key will always have the first element less than the second element. We use
        \c createKey to ensure this ordering when adding elements to \c corrs_ and when looking up elements in
        \c corrs_.
    */
    CorrelationKey createKey(const RiskFactor& f_1, const RiskFactor& f_2) const;

    //! Store the correlation between two factors.
    std::map<CorrelationKey, QuantLib::Handle<QuantLib::Quote>> corrs_;
};

} // namespace data
} // namespace ore
