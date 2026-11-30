// Host test of n48_boost_pure.h (the static_asserts are the test; this file only has to compile and run).
#include <cstdio>
#include "../src/amd/n48_boost_pure.h"
int main() {
    using namespace n48boost;
    State s {}; int armed = 0;
    for (uint64_t t = 1000000000ull; t < 3000000000ull; t += 85000000ull) armed += note(s, t, t + 20000000ull) ? 1 : 0;   // Photo Filter shape: 20 ms GPU per 85 ms
    std::printf("boost_test: Photo-Filter-shaped load armed the boost %d times; static_asserts passed\n", armed);
    return armed > 0 ? 0 : 1;
}
