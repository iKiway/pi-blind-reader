#pragma once

class LedController {
public:
    explicit LedController(int pin);

    void begin();
    void on();
    void off();
    void toggle();
    void set(bool enabled);
    bool isOn() const;

private:
    int pin_;
    bool state_ = false;
};
