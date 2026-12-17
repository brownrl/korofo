#pragma once

// A stable press advances once. Release must also settle before the next press.
class FrontlightLevels {
public:
    bool sample(bool pressed)
    {
        if (pressed != candidate_) {
            candidate_ = pressed;
            samples_ = 1;
        } else if (samples_ < 3) {
            ++samples_;
        }
        if (samples_ < 3 || stable_ == candidate_) return false;
        stable_ = candidate_;
        if (!stable_) return false;
        index_ = (index_ + 1) % 4;
        return true;
    }

    unsigned percent() const { return levels_[index_]; }

private:
    static constexpr unsigned levels_[4] = {0, 33, 66, 100};
    unsigned index_ = 0, samples_ = 0;
    bool candidate_ = false, stable_ = false;
};
