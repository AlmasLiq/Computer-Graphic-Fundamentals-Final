#pragma once
struct Score {
    int current = 0;
    int best = 0;

    void reset() { current = 0; }
    void onPass() {
        current++;
        if (current > best) best = current;
    }
};
