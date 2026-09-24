/*
 Copyright (C) 2016-2021 Quaternion Risk Management Ltd
 Copyright (C) 2021 Skandinaviska Enskilda Banken AB (publ)
 All rights reserved.

 This file is part of ORE, a free-software/open-source library
 for transparent pricing and risk analysis - http://opensourcerisk.org

 ORE is free software: you can redistribute it and/or modify it
 under the terms of the Modified BSD License. You should have received a
 copy of the license along with this program.
 The license is also available online at <http://opensourcerisk.org>

 This program is distributed on the basis that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the license for more details.
*/

#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/indexparser.hpp>
#include <ored/utilities/log.hpp>

#include <qle/indexes/fxindex.hpp>

#include <ql/errors.hpp>

#include <boost/algorithm/string.hpp>
#include <boost/lexical_cast.hpp>

#include <algorithm>
#include <map>

using namespace QuantLib;
using namespace QuantExt;
using namespace std;

namespace ore {
namespace data {

Real parseReal(const string& s) {
    try {
        return std::stod(s);
    } catch (const std::exception& ex) {
        QL_FAIL("Failed to parseReal(\"" << s << "\") " << ex.what());
    }
}

Real parseRealOrNull(const string& s) {
    if(s.empty())
        return Null<Real>();
    return parseReal(s);
}

bool tryParseReal(const string& s, QuantLib::Real& result) {
    try {
        result = std::stod(s);
    } catch (...) {
        result = Null<Real>();
        return false;
    }
    return true;
}

Integer parseInteger(const string& s) {
    try {
        return boost::lexical_cast<Integer>(s.c_str());
    } catch (std::exception& ex) {
        QL_FAIL("Failed to parseInteger(\"" << s << "\") " << ex.what());
    }
}

Natural parseNatural(const string& s) {
    try {
        return boost::lexical_cast<Natural>(s.c_str());
    } catch (std::exception& ex) {
        QL_FAIL("Failed to parseNatural(\"" << s << "\") " << ex.what());
    }
}

bool parseBool(const string& s) {
    static map<string, bool> b = {{"Y", true},      {"YES", true},    {"TRUE", true},   {"True", true},
                                  {"true", true},   {"1", true},      {"N", false},     {"NO", false},
                                  {"FALSE", false}, {"False", false}, {"false", false}, {"0", false}};

    auto it = b.find(s);
    if (it != b.end()) {
        return it->second;
    } else {
        QL_FAIL("Cannot convert \"" << s << "\" to bool");
    }
}


std::vector<string> parseListOfValues(string s, const char escape, const char delim, const char quote) {
    boost::trim(s);
    std::vector<string> vec;
    boost::escaped_list_separator<char> sep(escape, delim, quote);
    boost::tokenizer<boost::escaped_list_separator<char>> tokens(s, sep);
    for (auto r : tokens) {
        boost::trim(r);
        vec.push_back(r);
    }
    return vec;
}

std::vector<int> parseListOfValuesAsInt(string s, const char escape, const char delim, const char quote) {
    boost::trim(s);
    std::vector<int> vec;
    boost::escaped_list_separator<char> sep(escape, delim, quote);
    boost::tokenizer<boost::escaped_list_separator<char>> tokens(s, sep);
    for (auto r : tokens) {
        boost::trim(r);
        vec.push_back(std::stoi(r));
    }
    return vec;
}


std::vector<std::string> getCorrelationTokens(const std::string& name) {
    // Look for & first as it avoids collisions with : which can be used in an index name
    // if it is not there we fall back on the old behaviour
    string delim;
    if (name.find('&') != std::string::npos)
        delim = "&";
    else
        delim = "/:,";
    vector<string> tokens;
    boost::split(tokens, name, boost::is_any_of(delim));
    QL_REQUIRE(tokens.size() == 2,
               "invalid correlation name '" << name << "', expected Index2:Index1 or Index2/Index1 or Index2&Index1");
    return tokens;
}

string fxDominance(const string& s1, const string& s2) {

    // short cut for trivial inputs EUR,EUR => EUREUR

    if (s1 == s2)
        return s1 + s2;

    // This should run even if we don't have s1 or s2 in our table, it should not throw
    // It will also work if s1 == s2

    static vector<string> dominance = {// Precious Metals (always are before currencies, Metal crosses are not
                                       // common so the ordering of the actual 4 here is just the standard order we see
                                       "XAU", "XAG", "XPT", "XPD",
                                       // The majors (except JPY)
                                       "EUR", "GBP", "AUD", "NZD", "USD", "CAD", "CHF", "ZAR",
                                       // The rest - not really sure about some of these (MXNSEK anyone)
                                       "MYR", "SGD",               // not sure of order here
                                       "DKK", "NOK", "SEK",        // order here is correct
                                       "HKD", "THB", "TWD", "MXN", // not sure of order here
                                       "CNY", "CNH",

                                       // JPY at the end (of majors)
                                       "JPY",
                                       // JPYIDR and JPYKRW - who knew!
                                       "IDR", "KRW"};

    auto p1 = std::find(dominance.begin(), dominance.end(), s1);
    auto p2 = std::find(dominance.begin(), dominance.end(), s2);

    // if both on the list - we return the first one first
    if (p1 != dominance.end() && p2 != dominance.end()) {
        if (p1 > p2)
            return s2 + s1;
        else
            return s1 + s2;
    }
    // if nether on the list - we return s1+s2
    if (p1 == dominance.end() && p2 == dominance.end()) {
        WLOG("No dominance for either " << s1 << " or " << s2 << " assuming " << s1 + s2);
        return s1 + s2;
    }

    // if one on the list - we return that first (unless it's JPY - in which case it's last)
    if (s1 == "JPY")
        return s2 + s1;
    else if (s2 == "JPY")
        return s1 + s2;
    else {
        if (p1 != dominance.end())
            return s1 + s2;
        else
            return s2 + s1;
    }
}

string normaliseFxIndex(const std::string& indexName) {
    auto fx = ore::data::parseFxIndex(indexName);
    std::string ccy1 = fx->sourceCurrency().code();
    std::string ccy2 = fx->targetCurrency().code();
    if (ore::data::fxDominance(ccy1, ccy2) != ccy1 + ccy2)
        return ore::data::inverseFxIndex(indexName);
    else
        return indexName;
}


std::vector<std::string> pairToStrings(std::pair<std::string, std::string> p) {
    std::vector<std::string> pair = {p.first, p.second};
    return pair;
}


std::string splitByLastDelimiter(const std::string& source, const std::string& delimiter) {
    if (source.find_last_of(delimiter) != std::string::npos )
        return source.substr(source.find_last_of(delimiter) + 1);
    else 
        return std::string();
}

std::string removeAfterLastDelimiter(const std::string& source, const std::string& delimiter) {
    auto const pos = source.find_last_of(delimiter);
    return source.substr(0, pos);
}


} // namespace data
} // namespace ore
