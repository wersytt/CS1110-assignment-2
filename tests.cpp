#include "planner.hpp"
#include "report.hpp"

#include <iostream>
#include <sstream>
#include <string_view>
#include <vector>

namespace {

int failures = 0;

void expect(bool condition, std::string_view name) {
    if (!condition) {
        std::cerr << "FAIL: " << name << '\n';
        ++failures;
    }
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
    expect(plan.scheduled.size() == 1, "exact budget fits");
    expect(plan.remaining_sheets == 0, "no sheets left");
    const auto report = summarize(plan, 1'000'000);
    expect(report.total_cost_micros == 2'500'000'000, "report cost total");
    expect(report.total_sheets == 2500, "report sheet total");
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
    expect(plan.invalid[0] == 15, "job validation tests: job with < 1 page should be declined");
    expect(plan.invalid[1] == 17, "job validation tests: job with > 100 pages should be declined");
    expect(plan.invalid[2] == 20, "job validation tests: job with < 1 copies should be declined");
    expect(plan.invalid[3] == 21, "job validation tests: job with > 50 copies should be declined");
}


}

int main() {
    test_small_job();
    test_bad_job_and_exact_budget();
    // Call your regression tests here and use expect() for their assertions.
    test_max_everything();
    job_validation_tests();
    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "All checks passed\n";
    return 0;
}
