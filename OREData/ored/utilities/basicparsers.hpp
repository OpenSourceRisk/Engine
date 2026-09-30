/*
 Copyright (C) 2016 Quaternion Risk Management Ltd
 All rights reserved.
*/

#pragma once

#include <ql/types.hpp>

#include <boost/algorithm/string/trim.hpp>
#include <boost/tokenizer.hpp>

#include <functional>
#include <iosfwd>
#include <string>
#include <utility>
#include <vector>

namespace ore {
namespace data {

using std::string;

QuantLib::Real parseReal(const string& s);
QuantLib::Real parseRealOrNull(const string& s);
bool tryParseReal(const string& s, QuantLib::Real& result);
QuantLib::Integer parseInteger(const string& s);
QuantLib::Natural parseNatural(const string& s);
bool parseBool(const string& s);

template <class T> std::vector<T> parseListOfValues(string s, std::function<T(string)> parser) {
    boost::trim(s);
    std::vector<T> vec;
    boost::char_separator<char> sep(",");
    boost::tokenizer<boost::char_separator<char>> tokens(s, sep);
    for (auto r : tokens) {
        boost::trim(r);
        vec.push_back(parser(r));
    }
    return vec;
}

template <class T> std::vector<T> parseListOfValuesAsInt(string s, std::function<T(string)> parser) {
    boost::trim(s);
    std::vector<T> vec;
    boost::char_separator<char> sep(",");
    boost::tokenizer<boost::char_separator<char>> tokens(s, sep);
    for (auto r : tokens) {
        boost::trim(r);
        vec.push_back(parser(r));
    }
    return vec;
}

template <class T, class F> std::vector<T> parseVectorOfValues(std::vector<std::string> str, F parser) {
    std::vector<T> vec;
    vec.reserve(str.size());
    for (const auto& s : str)
        vec.push_back(parser(s));
    return vec;
}

std::vector<string> parseListOfValues(string s, const char escape = '\\', const char delim = ',',
                                      const char quote = '\"');
std::vector<int> parseListOfValuesAsInt(string s, const char escape = '\\', const char delim = ',',
                                        const char quote = '\"');

template <class T> bool tryParse(const std::string& str, T& obj, std::function<T(const std::string&)> parser) {
    try {
        obj = parser(str);
    } catch (...) {
        return false;
    }
    return true;
}

std::vector<std::string> pairToStrings(std::pair<std::string, std::string> p);
std::string splitByLastDelimiter(const std::string& s, const std::string& delimiter);
std::string removeAfterLastDelimiter(const std::string& s, const std::string& delimiter);
std::vector<std::string> getCorrelationTokens(const std::string& name);
string fxDominance(const string& s1, const string& s2);
string normaliseFxIndex(const std::string& indexName);

} // namespace data
} // namespace ore
