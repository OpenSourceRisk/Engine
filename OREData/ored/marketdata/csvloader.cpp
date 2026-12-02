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

#include <ored/marketdata/csvloader.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/dateparsers.hpp>

#include <qle/indexes/dividendmanager.hpp>

#include <boost/algorithm/string.hpp>

#include <fstream>
#include <sstream>

namespace ore {
namespace data {

using namespace QuantLib;
using QuantExt::Dividend;
using std::string;
using std::ifstream;
using std::istream;
using std::istringstream;

CSVLoader::CSVLoader(bool implyTodaysFixings, Date fixingCutOffDate)
    : implyTodaysFixings_(implyTodaysFixings), fixingCutOffDate_(fixingCutOffDate) {}

void CSVLoader::fromBuffers(const string& marketData, const string& fixingData) {

    istringstream marketStream(marketData);
    loadStream(marketStream, DataType::Market, "CSV buffer");

    if (!fixingData.empty()) {
        istringstream fixingStream(fixingData);
        loadStream(fixingStream, DataType::Fixing, "CSV buffer");
    }
}

void CSVLoader::fromFiles(const string& marketFilename, const string& fixingFilename, const string& dividendFilename) {
    loadFile(marketFilename, DataType::Market);
    loadFile(fixingFilename, DataType::Fixing);
    if (!dividendFilename.empty())
        loadFile(dividendFilename, DataType::Dividend);
}

void CSVLoader::fromFiles(const vector<string>& marketFiles, const vector<string>& fixingFiles,
    const vector<string>& dividendFiles) {

    for (const auto& marketFile : marketFiles)
        loadFile(marketFile, DataType::Market);

    for (const auto& fixingFile : fixingFiles)
        loadFile(fixingFile, DataType::Fixing);

    for (const auto& dividendFile : dividendFiles)
        loadFile(dividendFile, DataType::Dividend);
}

const char* CSVLoader::toString(DataType dataType) {
    switch (dataType) {
    case DataType::Market:
        return "market";
    case DataType::Fixing:
        return "fixing";
    case DataType::Dividend:
        return "dividend";
    }
    QL_FAIL("CSVLoader: unknown data type.");
}

void CSVLoader::loadStream(istream& stream, DataType dataType, const string& source) {

    LOG("CSVLoader: start loading " << toString(dataType) << " data from " << source);

    // Helper to determine if a fixing should be added or not given its fixing date `d`.
    Date today = Settings::instance().evaluationDate();
    auto shouldAddFixing = [today, this](const Date& d) {
        return d < today || (d == today && !implyTodaysFixings_) ||
            (fixingCutOffDate_ != Date() && d <= fixingCutOffDate_);
    };

    // Process each line of the stream.
    string line;
    while (getline(stream, line)) {

        // Remove all leading and trailing spaces from line.
        boost::trim(line);

        // Skip blank and comment lines.
        if (line.empty() || line[0] == '#')
            continue;

        // There is a subtle issue with `boost::token_compress_on` below for Dividend handling from csv file.
        // We effectively only support 3 dividend formats:
        // Format                                  | payDate          | announcementDate
        // date,key,value                          | defaults to date | defaults to date
        // date,key,value,payDate                  | supplied         | defaults to date
        // date,key,value,payDate,announcementDate | supplied         | supplied
        // We can't leave payDate empty while supplying announcementDate even though the code below supports it.

        // Tokenise the line to get the strings.
        vector<string> tokens;
        boost::split(tokens, line, boost::is_any_of(",;\t "), boost::token_compress_on);

        // Validation.
        QL_REQUIRE(dataType == DataType::Dividend ? tokens.size() >= 3 && tokens.size() <= 5 : tokens.size() == 3,
            "Invalid CSVLoader line, unexpected number of columns: " << tokens.size() << ": " << line);

        // Parse the leading 3 string values.
        Date date = parseDate(tokens[0]);
        const string& key = tokens[1];
        Real value = parseReal(tokens[2]);

        // Add data point depending on data type.
        switch (dataType) {
        case DataType::Market:
            insertMarketDatum(date, key, value);
            break;

        case DataType::Fixing:
            if (shouldAddFixing(date))
                insertFixing(Fixing(date, key, value));
            break;

        case DataType::Dividend: {
            Date payDate = date;
            Date announcementDate = date;

            if (tokens.size() > 3 && !tokens[3].empty())
                payDate = parseDate(tokens[3]);

            if (tokens.size() > 4 && !tokens[4].empty())
                announcementDate = parseDate(tokens[4]);

            insertDividend(Dividend(date, key, value, payDate, announcementDate));
            break;
        }

        default:
            QL_FAIL("CSVLoader: unknown data type (" << static_cast<int>(dataType) << ").");
        }
    }

    // Log the cumulative total number of data points stored after loading from this source.
    switch (dataType) {
    case DataType::Market:
        for (const auto& [date, quotes] : data_)
            LOG("CSVLoader: " << quotes.size() << " market points stored for " << date << " after loading " << source);
        break;

    case DataType::Fixing:
        LOG("CSVLoader: " << fixings_.size() << " fixings stored after loading " << source);
        break;

    case DataType::Dividend:
        LOG("CSVLoader: " << dividends_.size() << " dividends stored after loading " << source);
        break;
    }
}

void CSVLoader::loadFile(const string& filename, DataType dataType) {
    ifstream file(filename);
    QL_REQUIRE(file.is_open(), "CSVLoader: error opening file " << filename);
    loadStream(file, dataType, filename);
}

} // namespace data
} // namespace ore
