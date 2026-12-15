#include "planner.hpp"
#include "report.hpp"

#include <iostream>
#include <sstream>
#include <string_view>
#include <vector>
#include <algorithm>

namespace {

int failures = 0;

void expect(bool condition, std::string_view name) {
    if (!condition) {
        std::cerr << "FAIL: " << name << '\n';
        ++failures;
    }
}

bool contains(const std::vector<int>& ids, int id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

bool same_plan(const Plan& a, const Plan& b) {
    bool same_items = true;
    if (a.scheduled.size() == b.scheduled.size()) {
        for (int i = 0; i < static_cast<int>(a.scheduled.size()); i++) {
            same_items = same_items && (a.scheduled[i].id == b.scheduled[i].id) && (a.scheduled[i].sheets == b.scheduled[i].sheets);
        }
        return same_items && (a.deferred == b.deferred) && (a.invalid == b.invalid) && (a.remaining_sheets == b.remaining_sheets);
    }
    return false;
}

void test_small_job() {
    const std::vector<Job> jobs{{1, 4, 2, true, Priority::normal}};
    const auto plan = make_plan(jobs, 10);
    expect(plan.scheduled.size() == 1, "one job scheduled");
    expect(plan.remaining_sheets == 6, "four sheets used");
    const auto report = summarize(plan, 200'000);
    expect(report.total_sheets == 4, "report sheet total");
    expect(report.total_cost_micros == 800'000, "report cost total");
}

void test_bad_job_and_exact_budget() {
    const std::vector<Job> jobs{
        {11, 0, 1, false, Priority::urgent},
        {12, 2, 1, false, Priority::normal},
    };
    std::ostringstream log;
    const auto plan = make_plan(jobs, 2, {LogLevel::info, &log});
    expect(plan.invalid == std::vector<int>{11}, "zero pages is invalid");
    expect(plan.scheduled.size() == 1, "exact budget fits");
    expect(plan.remaining_sheets == 0, "no sheets left");
    expect(log.str().find("WARN event=invalid_job job_id=11") != std::string::npos,
           "invalid-job diagnostic includes ID");
}

void test_max_everything() {
    const std::vector<Job> jobs{
        {13, 100, 50, true, Priority::urgent},
    };
    std::ostringstream log;
    const auto plan = make_plan(jobs, 2500, {LogLevel::info, &log});
    expect(plan.scheduled.size() == 1, "test max everything: exact budget should fit");
    expect(plan.remaining_sheets == 0, "test max everything: must be no sheets left");
    const auto report = summarize(plan, 1'000'000);
    expect(report.total_cost_micros == 2'500'000'000, "test max everything: report cost total should be 2'500'000'000");
    expect(report.total_sheets == 2500, "test max everything: report sheet total should be 2500");
}

void job_validation_tests() {
    const std::vector<Job> jobs{
        {14, 1, 2, false, Priority::normal},
        {15, 0, 2, false, Priority::normal},
        {16, 100, 2, false, Priority::normal},
        {17, 101, 2, false, Priority::normal},
        {18, 2, 1, false, Priority::normal},
        {19, 2, 50, false, Priority::normal},
        {20, 2, 0, false, Priority::normal},
        {21, 2, 51, false, Priority::normal},
    }; 
    std::ostringstream log;
    const auto plan = make_plan(jobs, 4444, {LogLevel::info, &log});
    expect(plan.invalid == std::vector<int>{15, 17, 20, 21}, "job validation tests: validation works correctly");
    expect(contains(plan.invalid, 15), "job validation tests: job with < 1 page should be declined");
    expect(contains(plan.invalid, 17), "job validation tests: job with > 100 pages should be declined");
    expect(contains(plan.invalid, 20), "job validation tests: job with < 1 copies should be declined");
    expect(contains(plan.invalid, 21), "job validation tests: job with > 50 copies should be declined");
    expect(!contains(plan.invalid, 14), "job validation tests: job with exactly 1 page should be fine");
    expect(!contains(plan.invalid, 16), "job validation tests: job with exactly 100 pages should be fine");
    expect(!contains(plan.invalid, 18), "job validation tests: job with exactly 1 copy should be fine");
    expect(!contains(plan.invalid, 19), "job validation tests: job with exactly 50 copies should be fine");
}

void int_overflow_report_test() {
    Plan my_plan = {{{13, 2500}}, {}, {}, 2500};
    const auto report = summarize(my_plan, 1'000'000);
    expect(report.total_cost_micros == 2'500'000'000, "int overflow report test: report cost total should be 2'500'000'000");
    expect(report.total_sheets == 2500, "int overflow report test: report sheet total should be 2500");
}

void priority_resolution_test() {
    const std::vector<Job> jobs{
        {22, 100, 50, true, Priority::normal},
        {23, 100, 50, true, Priority::urgent},
    };
    std::ostringstream log;
    const auto plan = make_plan(jobs, 2500, {LogLevel::info, &log});
    expect(contains(plan.deferred, 22), "priority resolution test: normal priority should go after the urgent");
    expect(!contains(plan.deferred, 23), "priority resolution test: urgent priority should go first");
}

void duplex_round_up_test() {
    const std::vector<Job> jobs{
        {24, 5, 10, true, Priority::normal},
        {25, 8, 10, true, Priority::normal},
    };
    std::ostringstream log;
    const auto plan = make_plan(jobs, 150, {LogLevel::debug, &log});
    expect(plan.scheduled.size() == 2, "duplex round-up test: both jobs should be scheduled");
    expect(plan.scheduled[0].sheets == 30, "duplex round-up test: odd pages count should be rounded up with duplex on true (5 / 2 = 3, 3 * 10 = 30)");
    expect(plan.scheduled[1].sheets == 40, "duplex round-up test: even pages should return normal values (8 / 2 = 4, 4 * 10 = 40. if this test is broken, the round-up is wrong)");
}

void deferred_cases_flow_test() {
    const std::vector<Job> jobs{
        {26, 1, 5, true, Priority::normal},
        {27, 100, 50, true, Priority::normal},
        {28, 5, 5, true, Priority::normal},
    };
    std::ostringstream log;
    const auto plan = make_plan(jobs, 100, {LogLevel::info, &log});
    expect(contains(plan.deferred, 27), "deferred cases flow test: out-of-budget job should be deferred");
    expect(plan.scheduled.at(1).id == 28, "deferred cases flow test: the cases after the deferred one should be scheduled if they fit");
}

void logging_tests() {
    const std::vector<Job> jobs{
        {29, 101, 500, false, Priority::normal},
        {30, 1, 5, true, Priority::urgent},
    };
    std::ostringstream log1;
    std::ostringstream log2;
    std::ostringstream log3;
    const auto plan1 = make_plan(jobs, 2500, {LogLevel::off, &log1});
    const auto plan2 = make_plan(jobs, 2500, {LogLevel::info, &log2});
    const auto plan3 = make_plan(jobs, 2500, {LogLevel::debug, &log3});
    
    expect(log1.str().empty(), "logging tests: LogLevel::off shouldn't produce logs");
    expect(log2.str().find("WARN") != std::string::npos, "logging tests: LogLevel::info should produce warnings");
    expect(log2.str().find("INFO") != std::string::npos, "logging tests: LogLevel::info should produce info");
    expect(log2.str().find("DEBUG") == std::string::npos, "logging tests: LogLevel::info shouldn't produce debug");
    expect(log2.str().find("WARN event=invalid_job") != std::string::npos, "logging tests: LogLevel::info should put error event in the warnings");
    expect(log2.str().find("WARN event=invalid_job job_id=29") != std::string::npos, "logging tests: LogLevel::info should put job id in the warnings");
    expect(log2.str().find("WARN event=invalid_job job_id=29 reason=limits") != std::string::npos, "logging tests: LogLevel::info should put reason in the warnings");
    expect(log2.str().find("INFO event=job_scheduled") != std::string::npos, "logging tests: LogLevel::info should put success event in the output");
    expect(log2.str().find("INFO event=job_scheduled job_id=30") != std::string::npos, "logging tests: LogLevel::info should put id in the output");
    expect(log2.str().find("INFO event=job_scheduled job_id=30 sheets=5") != std::string::npos, "logging tests: LogLevel::info should put sheets amount in the output");
    expect(log3.str().find("DEBUG") != std::string::npos, "logging tests: LogLevel::debug should produce debug");
    expect(log3.str().find("INFO") != std::string::npos, "logging tests: LogLevel::debug should produce info");
    expect(log3.str().find("WARN") != std::string::npos, "logging tests: LogLevel::debug should produce warnings");
    expect(log3.str().find("WARN event=invalid_job") != std::string::npos, "logging tests: LogLevel::debug should put error event in the warnings");
    expect(log3.str().find("WARN event=invalid_job job_id=29") != std::string::npos, "logging tests: LogLevel::debug should put job id in the warnings");
    expect(log3.str().find("WARN event=invalid_job job_id=29 reason=limits") != std::string::npos, "logging tests: LogLevel::debug should put reason in the warnings");
    expect(log3.str().find("INFO event=job_scheduled") != std::string::npos, "logging tests: LogLevel::debug info should put success event in the output");
    expect(log3.str().find("INFO event=job_scheduled job_id=30") != std::string::npos, "logging tests: LogLevel::debug info should put id in the output");
    expect(log3.str().find("INFO event=job_scheduled job_id=30 sheets=5") != std::string::npos, "logging tests: LogLevel::debug info should put sheets amount in the output");    
    expect(log3.str().find("DEBUG event=schedule_details") != std::string::npos, "logging tests: LogLevel::debug debug should have event in it");
    expect(log3.str().find("DEBUG event=schedule_details job_id=30") != std::string::npos, "logging tests: LogLevel::debug debug should have job id in it");
    expect(log3.str().find("DEBUG event=schedule_details job_id=30 required_sheets=5") != std::string::npos, "logging tests: LogLevel::debug debug should have required sheets in it");
    expect(log3.str().find("DEBUG event=schedule_details job_id=30 required_sheets=5 remaining_sheets=2500") != std::string::npos, "logging tests: LogLevel::debug debug should have remaining sheets in it");
    expect(log3.str().find("DEBUG event=schedule_details job_id=30 required_sheets=5 remaining_sheets=2500 job_pages=1") != std::string::npos, "logging tests: LogLevel::debug debug should have job pages in it");
    expect(log3.str().find("DEBUG event=schedule_details job_id=30 required_sheets=5 remaining_sheets=2500 job_pages=1 job_copies=5") != std::string::npos, "logging tests: LogLevel::debug debug should have job copies in it");
    expect(log3.str().find("DEBUG event=schedule_details job_id=30 required_sheets=5 remaining_sheets=2500 job_pages=1 job_copies=5 duplex=true") != std::string::npos, "logging tests: LogLevel::debug debug should have duplex bool in it");
    expect(log3.str().find("DEBUG event=schedule_details job_id=30 required_sheets=5 remaining_sheets=2500 job_pages=1 job_copies=5 duplex=true priority=urgent") != std::string::npos, "logging tests: LogLevel::debug debug should have priority in it");
    expect(same_plan(plan1, plan2) && same_plan(plan2, plan3), "logging tests: any logging type shouldn't impact the planning flow");
}

}    

int main() {
    test_small_job();
    test_bad_job_and_exact_budget();
    // Call your regression tests here and use expect() for their assertions.
    int_overflow_report_test();
    test_max_everything();
    job_validation_tests();
    priority_resolution_test();
    duplex_round_up_test();
    deferred_cases_flow_test();
    logging_tests();
    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "All checks passed\n";
    return 0;
}
