#pragma once
#include <chrono>
#include <cstdint>
namespace ns3 { namespace graspbench {
struct CycleTiming { double s1Us=0, s2Us=0, historyUs=0, inferenceUs=0; uint64_t inferenceCalls=0; };
extern thread_local bool enabled;
extern thread_local CycleTiming last;
using Clock=std::chrono::steady_clock;
inline Clock::time_point Stamp() { return enabled ? Clock::now() : Clock::time_point{}; }
inline double ElapsedUs(Clock::time_point start) { return std::chrono::duration<double,std::micro>(Clock::now()-start).count(); }
}}
