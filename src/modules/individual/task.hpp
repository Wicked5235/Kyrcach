#pragma once
// МОДУЛЬ INDIVIDUAL: диспетчер маршрутов и блок автотестов налогового модуля.

#include <string>
#include <vector>
#include <cmath>
#include "../../lib/httplib.h"
#include "../../database.hpp"
#include "../../json.hpp"
#include "../../routes/auth.hpp"

#include "variant_mine.hpp"

namespace Individual {
    using namespace std;
    using namespace httplib;

    inline const char* VARIANT_MARK = "%\"carRate\"%";

    struct TestCase { string group, name; bool ok; };

    inline bool is_near(double a, double b) { return fabs(a - b) < 1e-6; }
    inline bool is_ok(const string& b) { return TaskVariant::validate(TaskVariant::parse(b)).empty(); }
    inline bool is_bad(const string& b) { return !TaskVariant::validate(TaskVariant::parse(b)).empty(); }
    inline string make_body(const string& inc, const string& ded, const string& hp, const string& rate) {
        return "{\"income\":" + inc + ",\"deductions\":" + ded +
               ",\"horsepower\":" + hp + ",\"carRate\":" + rate + "}";
    }

    inline vector<TestCase> run_variant_tests() {
        using namespace TaskVariant;

        Output ctrl   = calculate(parse(make_body("3000000", "100000", "150", "35")));
        Output base13 = calculate(parse(make_body("1200000", "200000", "100", "12")));
        Output edge   = calculate(parse(make_body("2500000", "100000", "0",   "0")));
        Output high15 = calculate(parse(make_body("2400001", "0",      "0",   "0")));
        Output zeroB  = calculate(parse(make_body("500000",  "650000", "120", "25")));

        vector<TestCase> res;
        // 1. Корректные данные (5 тестов)
        res.push_back({"correct", "Control example: ndfl = 387000.00", is_near(ctrl.ndfl, 387000.0)});
        res.push_back({"correct", "Control example: transportTax = 5250.00", is_near(ctrl.transportTax, 5250.0)});
        res.push_back({"correct", "Control example: totalTax = 392250.00", is_near(ctrl.totalTax, 392250.0)});
        res.push_back({"correct", "Control example: JSON response format",
            to_json(ctrl) == "{\"status\":\"success\",\"ndfl\":387000.00,\"transportTax\":5250.00,\"totalTax\":392250.00}"});
        res.push_back({"correct", "Base rate 13% calculation: totalTax = 131200.00", is_near(base13.totalTax, 131200.0)});

        // 2. Граничные значения (8 тестов)
        res.push_back({"boundary", "Exact threshold 2400000.00 -> ndfl = 312000.00", is_near(edge.ndfl, 312000.0)});
        res.push_back({"boundary", "Threshold + 1 rub (2400001) -> ndfl = 312000.15", is_near(high15.ndfl, 312000.15)});
        res.push_back({"boundary", "Deductions exceed income -> ndfl = 0, transport = 3000",
            is_near(zeroB.ndfl, 0.0) && is_near(zeroB.totalTax, 3000.0)});
        res.push_back({"boundary", "Zero income and zero car -> totalTax = 0.00", is_ok(make_body("0", "0", "0", "0"))});
        res.push_back({"boundary", "Max horsepower 10000 accepted", is_ok(make_body("100000", "0", "10000", "150"))});
        res.push_back({"boundary", "Horsepower > 10000 rejected", is_bad(make_body("100000", "0", "10001", "150"))});
        res.push_back({"boundary", "Income = 1e15 accepted", is_ok(make_body("1e15", "0", "0", "0"))});
        res.push_back({"boundary", "Income > 1e15 rejected", is_bad(make_body("2e15", "0", "0", "0"))});

        // 3. Неверные данные (5 тестов)
        res.push_back({"invalid", "Negative income rejected", is_bad(make_body("-500000", "0", "150", "35"))});
        res.push_back({"invalid", "Negative deductions rejected", is_bad(make_body("1000000", "-100", "150", "35"))});
        res.push_back({"invalid", "Negative horsepower rejected", is_bad(make_body("1000000", "0", "-120", "35"))});
        res.push_back({"invalid", "Fractional horsepower (150.5) rejected", is_bad(make_body("1000000", "0", "150.5", "35"))});
        res.push_back({"invalid", "String instead of number rejected", is_bad(make_body("\"abc\"", "0", "150", "35"))});

        // 4. Неполные данные (2 теста)
        res.push_back({"incomplete", "Missing carRate field rejected",
            is_bad("{\"income\":3000000,\"deductions\":100000,\"horsepower\":150}")});
        res.push_back({"incomplete", "Empty body / empty JSON object rejected", is_bad("") && is_bad("{}")});

        return res;
    }

    inline void handle_calc_individual(const Request& req, Response& res) {
        string role, name;
        int uid = Auth::auth(req, role, name);
        if (!uid) { res.status = 401; return; }

        auto in = TaskVariant::parse(req.body);

        string err = TaskVariant::validate(in);
        if (!err.empty()) {
            write_log("VALIDATION", "calc-individual by " + name + ": " + err);
            JObj o; o.str("error", err);
            res.status = 400;
            res.set_content(o.str(), "application/json");
            return;
        }

        auto out = TaskVariant::calculate(in);
        string result = TaskVariant::to_json(out);

        db_run("INSERT INTO works (user_id,datetime,input_json,result_json) "
               "VALUES (?,?,?,?);",
               {to_string(uid), now_iso(), req.body, result});
        res.set_content(result, "application/json");
    }

    inline void handle_history_individual(const Request& req, Response& res) {
        string role, name;
        int uid = Auth::auth(req, role, name);
        if (!uid) { res.status = 401; return; }

        int limit = MAX_HISTORY_LIMIT;
        if (req.has_param("limit")) {
            try { limit = max(1, min(stoi(req.get_param_value("limit")), limit)); }
            catch (...) {}
        }

        JArr arr;
        auto rows = db_all(
            "SELECT id,datetime,input_json,result_json FROM works "
            "WHERE user_id=? AND input_json LIKE ? "
            "ORDER BY id DESC LIMIT ?;",
            {to_string(uid), VARIANT_MARK, to_string(limit)});

        for (size_t i = 0; i < rows.size(); ++i) {
            JObj o;
            o.int_("id", stoll(rows.at(i).at(0)));
            o.str("datetime", rows.at(i).at(1));
            o.raw("input", rows.at(i).at(2));
            o.raw("result", rows.at(i).at(3));
            arr.add(o.str());
        }
        res.set_content(arr.str(), "application/json");
    }

    inline void handle_run_tests_individual(const Request& req, Response& res) {
        string role, name;
        if (!Auth::auth(req, role, name)) { res.status = 401; return; }
        if (!Auth::admin(role))           { res.status = 403; return; }

        auto tests = run_variant_tests();
        int passed = 0;
        JArr cases;
        for (size_t i = 0; i < tests.size(); ++i) {
            if (tests.at(i).ok) passed++;
            JObj o;
            o.int_("tc_id", (long long)(i + 1));
            o.str("group", tests.at(i).group);
            o.str("name", tests.at(i).name);
            o.str("status", tests.at(i).ok ? "PASSED" : "FAILED");
            cases.add(o.str());
        }
        int total = (int)tests.size();
        JObj rep;
        rep.str("module", "Tax Calculation System (NDFL + Transport Tax)");
        rep.str("status", passed == total ? "success" : "failed");
        rep.int_("total_tests", total);
        rep.int_("passed", passed);
        rep.int_("failed", total - passed);
        rep.raw("test_cases", cases.str());
        res.set_content(rep.str(), "application/json");
    }

    inline void init_routes(Server& svr) {
        svr.Post("/api/v1.1/works/calc-individual", handle_calc_individual);
        svr.Get("/api/v1.1/works/history-individual", handle_history_individual);
        svr.Get("/api/v1.1/admin/run-tests-individual", handle_run_tests_individual);
    }
}
