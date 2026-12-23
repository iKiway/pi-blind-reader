#include "LedController.hpp"

#include <Arduino.h>

LedController::LedController(int pin) : pin_(pin) {}

void LedController::begin() {
    pinMode(pin_, OUTPUT);
    off();
}

void LedController::on() {
    set(true);
}

void LedController::off() {
    set(false);
}

void LedController::toggle() {
    set(!state_);
}

void LedController::set(bool enabled) {
    state_ = enabled;
    digitalWrite(pin_, state_ ? HIGH : LOW);
}

bool LedController::isOn() const {
    return state_;
}
