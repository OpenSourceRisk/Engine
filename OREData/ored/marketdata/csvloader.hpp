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

/*! \file ored/marketdata/csvloader.hpp
    \brief Load market data from CSV files.
    \ingroup marketdata
*/

#pragma once

#include <ored/marketdata/storedloader.hpp>

#include <ql/time/date.hpp>

#include <istream>
#include <string>
#include <vector>

namespace ore {
namespace data {

/*!
 * Utility class for loading market quotes, fixings and dividend data from files.
 *
 * Data is loaded with the call to the constructor and inspectors can be called to then retrieve quotes, fixings and
 * dividends.
 *
 * \ingroup marketdata
 */
class CSVLoader : public StoredLoader {
public:
    //! Constructor
    CSVLoader(bool implyTodaysFixings = false, QuantLib::Date fixingCutOffDate = QuantLib::Date());

    //! Load market, fixing, and optionally dividend data from files.
    void fromFiles(const std::string& marketFilename, const std::string& fixingFilename,
        const std::string& dividendFilename = "");

    //! Load market, fixing, and optionally dividend data from multiple files.
    void fromFiles(const std::vector<std::string>& marketFiles, const std::vector<std::string>& fixingFiles,
        const std::vector<std::string>& dividendFiles = {});

    //! Load market and fixing data from in-memory CSV buffers.
    void fromBuffers(const std::string& marketData, const std::string& fixingData = "");

private:
    enum class DataType { Market, Fixing, Dividend };
    // For logging statements in loadStream.
    static const char* toString(DataType dataType);

    void loadFile(const std::string& filename, DataType dataType);
    // This method does the work.
    void loadStream(std::istream& stream, DataType dataType, const std::string& source);

    bool implyTodaysFixings_;
    QuantLib::Date fixingCutOffDate_;
};

} // namespace data
} // namespace ore
