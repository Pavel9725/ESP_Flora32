#pragma once
#include <Arduino.h>

namespace Config {
    
    // Настройки логирования
    constexpr bool DEBUG_ENABLED = true;          // Вкл/выкл подробную отладку
    constexpr size_t RAM_LOG_LINES = 50;          // Кол-во строк отладки в RAM для скрытого меню
    constexpr size_t MAX_HISTORY_SIZE = 51200;    // Макс. размер файла истории на Flash (50 КБ)

    // Количество зон полива (датчиков почвы и клапанов)
    constexpr uint8_t ZONES_COUNT = 4;

    // Мультиплексор CD74HC4067
    constexpr uint8_t MUX_S0  = 25;
    constexpr uint8_t MUX_S1  = 26;
    constexpr uint8_t MUX_S2  = 27;
    constexpr uint8_t MUX_S3  = 14;
    constexpr uint8_t MUX_SIG = 34; // Только вход (ADC1)
    constexpr uint8_t MUX_PWR = 13; // Питание датчиков (через MOSFET)

    // Исполнительные механизмы (MOSFET)
    constexpr uint8_t PUMP_PIN = 18;
    constexpr uint8_t VALVE_PINS[ZONES_COUNT] = {19, 23, 32, 33};

    // Датчик климата I2C (BME280)
    constexpr uint8_t I2C_SDA = 21;
    constexpr uint8_t I2C_SCL = 22;
    constexpr uint8_t BME_ADDR = 0x76; // Иногда бывает 0x77

    // Калибровка емкостных датчиков (значения АЦП от 0 до 4095)
    constexpr int SOIL_DRY_ADC = 3100; // Сухой воздух
    constexpr int SOIL_WET_ADC = 1300; // В стакане с водой

    // Настройки автополива
    constexpr uint8_t MOISTURE_THRESHOLD = 40;      // Порог включения (%)
    constexpr uint32_t MAX_WATERING_MS   = 120000;  // Защита: макс. полив 2 минуты
    constexpr uint32_t WATERING_COOLDOWN = 600000;  // Пауза после полива 10 минут
}
