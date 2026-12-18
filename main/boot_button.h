#pragma once

// Ignore BOOT if it was held at startup. Arm after a stable release.
class BootButton {
public:
    bool sample(bool pressed)
    {
        if (pressed != candidate_) {
            candidate_ = pressed;
            samples_ = 1;
        } else if (samples_ < 3) {
            ++samples_;
        }
        if (samples_ < 3) return false;
        if (!pressed) {
            armed_ = true;
            down_ = false;
            return false;
        }
        if (!armed_ || down_) return false;
        down_ = true;
        return true;
    }

private:
    bool candidate_ = false, armed_ = false, down_ = false;
    unsigned samples_ = 0;
};
