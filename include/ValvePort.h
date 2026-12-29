#pragma once
#include "config.h"

// Единственный владелец порта — задача полива. Неизвестное состояние
// снимается только записью нуля с последующим чтением всех восьми бит.
class ValvePort {
    bool known = false;
    uint8_t expected = 0;

public:
    bool ready() const { return known; }
    uint8_t mask() const { return expected; }
    bool matches(unsigned zone) const {
        return known && zone < Config::MAX_ZONES && expected == (1U << zone);
    }

    template<class Bus>
    bool verify(Bus& bus) {
        uint8_t value;
        known = known && bus.read(value) && value == expected;
        return known;
    }

    template<class Bus>
    bool close(Bus& bus) {
        expected = 0;
        known = bus.write(expected);
        return verify(bus);
    }

    template<class Bus>
    bool open(Bus& bus, unsigned zone, unsigned count) {
        if (!Config::validZoneCount(count) || zone >= count || expected || !verify(bus)) {
            known = false;
            return false;
        }
        expected = uint8_t(1U << zone);
        known = bus.write(expected);
        return verify(bus);
    }
};
