#pragma once
#include <stdint.h>
#include <stddef.h>

#ifndef FLORA_DEBUG
#define FLORA_DEBUG 0
#endif
#ifndef FLORA_PROTOTYPE
#define FLORA_PROTOTYPE 0
#endif

namespace Config {
    constexpr bool DEBUG_ENABLED = FLORA_DEBUG;
    constexpr uint8_t MAX_ZONES = 8;
    constexpr uint8_t DEFAULT_ZONES = 4;
    constexpr uint8_t ZONES_COUNT = DEFAULT_ZONES;
    constexpr uint8_t ZONE_LED_OFFSET = FLORA_PROTOTYPE ? 2 : 4;
    constexpr bool validZoneCount(unsigned n) { return n >= 1 && n <= MAX_ZONES; }
    static_assert(validZoneCount(DEFAULT_ZONES), "Invalid zone count");

    namespace Tasks {
        constexpr int networkCore = 0, controlCore = 1;
        constexpr unsigned network = 2, current = 6, irrigation = 5, water = 2, soil = 3, climate = 2, led = 1;
    }

    // Включить только после проверки типа датчика и распиновки платы.
    constexpr int WATER_TRIG_PIN = -1;
    constexpr int WATER_ECHO_PIN = -1;
    constexpr uint32_t WATER_ECHO_TIMEOUT_US = 30000;
    constexpr uint32_t CURRENT_IDLE_MS = 1000;
    constexpr uint32_t CURRENT_RUN_MS = 20;
    constexpr uint32_t CURRENT_IDLE_AGE_MS = 2000;
    constexpr uint32_t CURRENT_RUN_AGE_MS = 100;
    constexpr uint32_t CURRENT_STABLE_MS = 30000;
    constexpr uint32_t WATER_IDLE_MS = 10000;
    constexpr uint32_t WATER_ACTIVE_MS = 1000;
    constexpr uint32_t WATER_IDLE_MAX_AGE_MS = 15000;
    constexpr uint32_t WATER_ACTIVE_MAX_AGE_MS = 2500;
    constexpr uint32_t SOIL_MAX_AGE_MS = 45000;
    constexpr uint32_t SOIL_ACTIVE_AGE_MS = 5000;
    constexpr int CALIBRATION_SPREAD = 40;
    constexpr uint32_t CALIBRATION_TIMEOUT_MS = 600000;
    constexpr uint32_t VALVE_CLOSE_DELAY_MS = 500;
    constexpr uint32_t SERVICE_KEEPALIVE_MS = 5000;
    constexpr uint32_t SERVICE_LOSS_MS = 15000;
    constexpr uint32_t SERVICE_LIMIT_MS = 120000;
    constexpr uint32_t PUMP_RESTART_MS = 5000;
    constexpr uint32_t ZONE_SWITCH_DELAY_MS = 2000;
    constexpr uint32_t STACK_CHECK_MS = 60000;
    constexpr uint32_t STACK_WARN_BYTES = 512;
    constexpr size_t LOG_QUEUE_SIZE = 32;

    // Мультиплексор CD74HC4067
    constexpr uint8_t MUX_S0  = 14;
    constexpr uint8_t MUX_S1  = 27;
    constexpr uint8_t MUX_S2  = 26;
    constexpr uint8_t MUX_S3  = 25;
    constexpr uint8_t MUX_SIG = 34; // Только вход (ADC1)
    constexpr uint8_t MUX_PWR = 13; // Питание датчиков (через MOSFET)

    // Исполнительные механизмы (MOSFET)
    constexpr uint8_t PUMP_PIN = 18;
#if FLORA_PROTOTYPE
    constexpr uint8_t VALVE_PINS[] = {19, 23, 32, 33};
    static_assert(ZONES_COUNT == sizeof(VALVE_PINS), "Prototype has four valves");
#endif

    // Общая шина SHT41 и PCF8574. A2, A1, A0 по умолчанию на GND.
    constexpr uint32_t I2C_HZ = 100000;
    constexpr uint16_t I2C_TIMEOUT_MS = 25;
    constexpr uint32_t PCF_POLL_MS = 50;
    constexpr uint32_t PCF_MAX_AGE_MS = 150;
    constexpr uint32_t PCF_IDLE_MS = 500;
    constexpr unsigned PCF_ADDR = 0x20;
    static_assert(PCF_ADDR >= 0x20 && PCF_ADDR <= 0x27, "Expected PCF8574 address");
    constexpr uint8_t I2C_SDA  = 21;
    constexpr uint8_t I2C_SCL  = 22;
    constexpr uint8_t SHT_ADDR = 0x44;
    constexpr uint8_t CLIMATE_MAX_ERRORS = 3;   // Порог предупреждения и повторной инициализации


    // Калибровка емкостных датчиков (значения АЦП от 0 до 4095)
    constexpr int SOIL_DRY_ADC = 3100; // Сухой воздух
    constexpr int SOIL_WET_ADC = 1300; // В стакане с водой
    constexpr int SOIL_RAW_MIN_VALID = 200;    // ниже — Обрыв/КЗ
    constexpr int SOIL_RAW_MAX_VALID = 4000;   // выше — Обрыв/КЗ/помеха

    // Пороги и длительность полива задаются отдельно в ZoneSettings.
    // Время задержки включения насоса после открытия клапана
    constexpr uint32_t PUMP_START_DELAY_MS = 300;  // клапан открывается ~100–300 мс


    // Интервалы опроса и тайминги (в миллисекундах)
    constexpr uint32_t SOIL_POLL_INTERVAL_MS = 30000;
    constexpr uint32_t SOIL_ACTIVE_INTERVAL_MS = 2000;
    constexpr uint32_t SOIL_CALIB_INTERVAL_MS = 1000;
    constexpr uint32_t CLIMATE_POLL_INTERVAL_MS = FLORA_PROTOTYPE ? 3000 : 5000;
    constexpr uint32_t IRRIG_CHECK_INTERVAL_MS  = 1000; // Проверка клапанов каждую 1 сек
    constexpr uint32_t SENSOR_WARMUP_MS         = 200;  // Прогрев датчиков после подачи питания
    constexpr uint32_t MUX_SETTLE_MS            = 15;   // Стабилизация сигнала на 10м кабеле
    constexpr uint8_t MUX_SAMPLES               = 11;   // нечётное для медианы

    // Адресная светодиодная лента
    constexpr uint8_t LED_PIN            = 4;   // Свободный безопасный пин
    constexpr uint8_t LED_COUNT = ZONE_LED_OFFSET + MAX_ZONES;
    constexpr uint8_t LED_BRIGHTNESS     = 40;  // Яркость (0..255), 40 достаточно и не слепит
    constexpr uint32_t LED_UPDATE_MS = 100;



}
