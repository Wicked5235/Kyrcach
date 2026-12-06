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

    // Константы налогового законодательства и технические ограничения
    inline constexpr double NDFL_THRESHOLD   = 2400000.0; // Порог прогрессивной шкалы (2.4 млн руб.)
    inline constexpr double NDFL_RATE_BASE   = 0.13;      // Базовая ставка 13%
    inline constexpr double NDFL_RATE_HIGH   = 0.15;      // Повышенная ставка 15%
    inline constexpr double MAX_MONEY        = 1e15;      // Предел точности double до копеек
    inline constexpr int    MAX_HORSEPOWER   = 10000;     // Предел мощности (л.с.)
    inline constexpr double MAX_CAR_RATE     = 10000.0;   // Предел региональной ставки (руб./л.с.)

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

            while (p < body.size() && std::isspace((unsigned char)body[p])) ++p;
            if (p >= body.size() || body[p] != ':') return Read::Missing;
            ++p;
            while (p < body.size() && std::isspace((unsigned char)body[p])) ++p;
            if (p >= body.size()) return Read::NotNumber;

            char c = body[p];
            if (!(c == '-' || (c >= '0' && c <= '9'))) return Read::NotNumber;

            const char* begin = body.c_str() + p;
            char* end = nullptr;
            double v = std::strtod(begin, &end);
            if (end == begin || !std::isfinite(v)) return Read::NotNumber;

            size_t q = p + (size_t)(end - begin);
            while (q < body.size() && std::isspace((unsigned char)body[q])) ++q;
            if (q < body.size() && body[q] != ',' && body[q] != '}') return Read::NotNumber;

            value = v;
            return Read::Ok;
        }
    }

    // Парсинг JSON-тела запроса
    inline Input parse(const std::string& body) {
        Input in{};

        size_t first = body.find_first_not_of(" \t\r\n");
        size_t last  = body.find_last_not_of(" \t\r\n");
        if (first == std::string::npos || body[first] != '{' || body[last] != '}') {
            in.parse_error = "request body must be a JSON object";
            return in;
        }

        auto take_double = [&](const std::string& key, double& dst) {
            if (!in.parse_error.empty()) return;
            auto r = detail::read_number(body, key, dst);
            if (r == detail::Read::Missing)   in.parse_error = "missing field: " + key;
            if (r == detail::Read::NotNumber) in.parse_error = key + " must be a number";
        };

        take_double("income",     in.income);
        take_double("deductions", in.deductions);

        double hp_raw = 0.0;
        take_double("horsepower", hp_raw);
        if (in.parse_error.empty()) {
            if (std::floor(hp_raw) != hp_raw) {
                in.parse_error = "horsepower must be an integer";
            } else if (hp_raw < -2e9 || hp_raw > 2e9) {
                in.parse_error = "horsepower out of integer range";
            } else {
                in.horsepower = static_cast<int>(hp_raw);
            }
        }

        take_double("carRate", in.carRate);
        return in;
    }

    // Проверка правильности данных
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

        return "";
    }

    // Расчет НДФЛ и транспортного налога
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

    // Округление до копеек
    inline std::string money(double v) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.2f", v);
        return std::string(buf);
    }

    // Сборка ответа в JSON
    inline std::string to_json(const Output& out) {
        JObj o;
        o.str("status",       "success");
        o.raw("ndfl",         money(out.ndfl));
        o.raw("transportTax", money(out.transportTax));
        o.raw("totalTax",     money(out.totalTax));
        return o.str();
    }

} // namespace TaskVariant
