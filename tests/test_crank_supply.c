// SPDX-License-Identifier: Apache-2.0
#include "crank_supply.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    crank_supply_t supply = {0};
    assert(crank_supply_sample(&supply, 885));
    assert(crank_supply_sample(&supply, 5249));
    assert(!crank_supply_sample(&supply, 5250));
    assert(!crank_supply_sample(&supply, 866));
    assert(supply.latest_mv == 866 && supply.max_mv == 5250 && supply.inhibited);
    crank_supply_t spike = {0};
    assert(!crank_supply_sample(&spike, 5920));
    assert(!crank_supply_sample(&spike, 834));
    assert(spike.max_mv == 5920);
    crank_supply_t invalid = {0};
    assert(!crank_supply_sample(&invalid, -1));
    assert(!crank_supply_sample(&invalid, 880));
    puts("PASS: voltage estimate cutoff, peak retention and restart-only lockout");
}
