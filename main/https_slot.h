#pragma once

// Only one HTTP client may use TLS at a time. Both services share internal RAM.
bool https_slot_init();
bool https_slot_take();
void https_slot_give();

class HttpsSlot {
public:
    HttpsSlot() : held_(https_slot_take()) {}
    ~HttpsSlot() { release(); }
    HttpsSlot(const HttpsSlot &) = delete;
    HttpsSlot &operator=(const HttpsSlot &) = delete;
    explicit operator bool() const { return held_; }
    void release() { if (held_) { held_ = false; https_slot_give(); } }
private:
    bool held_;
};
