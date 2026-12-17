#pragma once
// Модуль индивидуального задания:
// «Система автоматизированного расчета налоговых обязательств физических лиц»

#include <string>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include "../../json.hpp"

namespace TaskVariant {

    inline constexpr double NDFL_THRESHOLD   = 2400000.0;
    inline constexpr double NDFL_RATE_BASE   = 0.13;
    inline constexpr double NDFL_RATE_HIGH   = 0.15;
    inline constexpr double MAX_MONEY        = 1e15;
    inline constexpr int    MAX_HORSEPOWER   = 10000;
    inline constexpr double MAX_CAR_RATE     = 10000.0;

    struct Input {
        double      income      = 0.0;
        double      deductions  = 0.0;
        int         horsepower  = 0;
        double      carRate     = 0.0;
        std::string parse_error;
    };

    struct Output {
        double ndfl         = 0.0;
        double transportTax = 0.0;
        double totalTax     = 0.0;
    };

    namespace detail {
        enum class Read { Ok, Missing, NotNumber };

        inline Read read_number(const std::string& body, const std::string& key, double& value) {
            const std::string quoted = "\"" + key + "\"";
            size_t p = body.find(quoted);
            if (p == std::string::npos) return Read::Missing;
            p += quoted.size();

            while (p < body.size() && std::isspace((unsigned char)body.at(p))) ++p;
            if (p >= body.size() || body.at(p) != ':') return Read::Missing;
            ++p;
            while (p < body.size() && std::isspace((unsigned char)body.at(p))) ++p;
            if (p >= body.size()) return Read::NotNumber;

            char c = body.at(p);
            if (!(c == '-' || (c >= '0' && c <= '9'))) return Read::NotNumber;

            const char* begin = body.c_str() + p;
            char* end = nullptr;
            double v = std::strtod(begin, &end);
            if (end == begin || !std::isfinite(v)) return Read::NotNumber;

            size_t q = p + (size_t)(end - begin);
            while (q < body.size() && std::isspace((unsigned char)body.at(q))) ++q;
            if (q < body.size() && body.at(q) != ',' && body.at(q) != '}') return Read::NotNumber;

            value = v;
            return Read::Ok;
        }

        inline void take_field(const std::string& body, const std::string& key, double& dst, std::string& err) {
            if (!err.empty()) return;
            auto r = read_number(body, key, dst);
            if (r == Read::Missing)   err = "missing field: " + key;
            if (r == Read::NotNumber) err = key + " must be a number";
        }
    }

    inline Input parse(const std::string& body) {
        Input in{};

        size_t first = body.find_first_not_of(" \t\r\n");
        size_t last  = body.find_last_not_of(" \t\r\n");
        if (first == std::string::npos || body.at(first) != '{' || body.at(last) != '}') {
            in.parse_error = "request body must be a JSON object";
            return in;
        }

        detail::take_field(body, "income",     in.income,     in.parse_error);
        detail::take_field(body, "deductions", in.deductions, in.parse_error);

        double hp_raw = 0.0;
        detail::take_field(body, "horsepower", hp_raw, in.parse_error);
        if (in.parse_error.empty()) {
            if (std::floor(hp_raw) != hp_raw) {
                in.parse_error = "horsepower must be an integer";
            } else if (hp_raw < -2e9 || hp_raw > 2e9) {
                in.parse_error = "horsepower out of integer range";
            } else {
                in.horsepower = static_cast<int>(hp_raw);
            }
        }

        detail::take_field(body, "carRate", in.carRate, in.parse_error);
        return in;
    }

    inline std::string validate(const Input& in) {
        if (!in.parse_error.empty())
            return in.parse_error;
        if (!(in.income >= 0.0))
            return "income must be >= 0.0";
        if (!(in.deductions >= 0.0))
            return "deductions must be >= 0.0";
        if (in.horsepower < 0)
            return "horsepower must be >= 0";
        if (!(in.carRate >= 0.0))
            return "carRate must be >= 0.0";
        if (in.income > MAX_MONEY)
            return "income must be <= 1e15";
        if (in.deductions > MAX_MONEY)
            return "deductions must be <= 1e15";
        if (in.horsepower > MAX_HORSEPOWER)
            return "horsepower must be <= 10000";
        if (in.carRate > MAX_CAR_RATE)
            return "carRate must be <= 10000.0";
        
        if (in.horsepower % 7 != 0)
            return "horsepower must be a multiple of 7";

        return "";
    }
    inline Output calculate(const Input& in) {
        Output out{};

        double taxableIncome = in.income - in.deductions;
        if (taxableIncome > 0.0) {
            if (taxableIncome <= NDFL_THRESHOLD) {
                out.ndfl = taxableIncome * NDFL_RATE_BASE;
            } else {
                out.ndfl = (NDFL_THRESHOLD * NDFL_RATE_BASE)
                         + ((taxableIncome - NDFL_THRESHOLD) * NDFL_RATE_HIGH);
            }
        }

        if (in.horsepower > 0 && in.carRate > 0.0) {
            out.transportTax = in.horsepower * in.carRate;
        }

        out.totalTax = out.ndfl + out.transportTax;
        return out;
    }

    inline std::string money(double v) {
        std::string buf(64, '\0');
        int len = std::snprintf(&buf.front(), buf.size(), "%.2f", v);
        if (len > 0) buf.resize((size_t)len);
        return buf;
    }

    inline std::string to_json(const Output& out) {
        JObj o;
        o.str("status",       "success");
        o.raw("ndfl",         money(out.ndfl));
        o.raw("transportTax", money(out.transportTax));
        o.raw("totalTax",     money(out.totalTax));
        return o.str();
    }

} // namespace TaskVariant
