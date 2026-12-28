#pragma once
#include <stdint.h>
#include <stddef.h>

namespace Config {
    
    // Настройки логирования
    constexpr bool DEBUG_ENABLED = true;          // Вкл/выкл подробную отладку
    constexpr size_t RAM_LOG_LINES = 50;          // Кол-во строк отладки в RAM для скрытого меню
    constexpr size_t MAX_HISTORY_SIZE = 51200;    // Макс. размер файла истории на Flash (50 КБ)

    // Количество зон полива (датчиков почвы и клапанов)
    constexpr uint8_t ZONES_COUNT = 4;

    constexpr uint32_t SOIL_MAX_AGE_MS = 15000;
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
    constexpr uint8_t VALVE_PINS[ZONES_COUNT] = {19, 23, 32, 33};

    // Датчик климата I2C (SHT31)
    constexpr uint8_t I2C_SDA  = 21;
    constexpr uint8_t I2C_SCL  = 22;
    constexpr uint8_t SHT_ADDR = 0x44;
    constexpr uint8_t CLIMATE_MAX_ERRORS = 3;   // 3 подряд NaN = датчик мёртв


    // Калибровка емкостных датчиков (значения АЦП от 0 до 4095)
    constexpr int SOIL_DRY_ADC = 3100; // Сухой воздух
    constexpr int SOIL_WET_ADC = 1300; // В стакане с водой
    constexpr int SOIL_RAW_MIN_VALID = 200;    // ниже — Обрыв/КЗ
    constexpr int SOIL_RAW_MAX_VALID = 4000;   // выше — Обрыв/КЗ/помеха

    // Настройки автополива
    constexpr uint8_t MOISTURE_START_PERCENT = 40;     // Включаем полив, если влажность ниже (%)
    constexpr uint8_t MOISTURE_STOP_PERCENT  = 70;     // Выключаем полив, когда достигли (%)
    constexpr uint32_t MAX_WATERING_MS       = 120000; // Защита: макс. полив 2 минуты
    constexpr uint32_t WATERING_COOLDOWN     = 600000; // Пауза после полива 10 минут

    // Время задержки включения наноса после открытия клапана
    constexpr uint32_t PUMP_START_DELAY_MS = 300;  // клапан открывается ~100–300 мс


    // Интервалы опроса и тайминги (в миллисекундах)
    constexpr uint32_t SOIL_POLL_INTERVAL_MS    = 5000; // Опрос почвы каждые 5 сек
    constexpr uint32_t CLIMATE_POLL_INTERVAL_MS = 3000; // Опрос воздуха каждые 3 сек
    constexpr uint32_t IRRIG_CHECK_INTERVAL_MS  = 1000; // Проверка клапанов каждую 1 сек
    constexpr uint32_t SENSOR_WARMUP_MS         = 200;  // Прогрев датчиков после подачи питания
    constexpr uint32_t MUX_SETTLE_MS            = 15;   // Стабилизация сигнала на 10м кабеле
    constexpr uint8_t MUX_SAMPLES               = 11;   // нечётное для медианы

    // Адресная светодиодная лента
    constexpr uint8_t LED_PIN            = 4;   // Свободный безопасный пин
    constexpr uint8_t LED_COUNT          = 6;   // 0: Система, 1: Насос, 2..5: Грядки 1..4
    constexpr uint8_t LED_BRIGHTNESS     = 40;  // Яркость (0..255), 40 достаточно и не слепит
    constexpr uint32_t LED_UPDATE_MS     = 250; // Обновление анимации 4 раза в секунду



}
