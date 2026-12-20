#include "../Shared/FramePolicy.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    const uint64_t t = 999000000;
    assert(ELFrameIsCurrent(t, t, t));
    assert(ELFrameIsCurrent(t, t + 199999999, t));
    assert(!ELFrameIsCurrent(t, t + 200000000, t));
    assert(!ELFrameIsCurrent(t, t + 1, t + 1));
    assert(!ELFrameIsCurrent(t + 1, t, t));
    assert(!ELFrameIsCurrent(0, 0, 0));
    assert(!ELFrameIsCurrent(1, UINT64_MAX, 0));
    assert(ELValidLayout(ELRow, ELHeight * ELRow));
    assert(ELValidLayout(ELRow + 64, ELHeight * (ELRow + 64)));
    assert(!ELValidLayout(ELRow - 1, ELHeight * ELRow));
    assert(!ELValidLayout(ELRow, ELHeight * ELRow - 1));
    assert(!ELValidLayout(SIZE_MAX, SIZE_MAX));
    puts("PASS stale, future, cross-session frames and invalid layouts");
}
