# MQTT · ESP_Flora32 и FastAPI

[Вернуться к ТЗ](SPECIFICATION.md) · Предлагаемый контракт версии 1.0.0 для согласования до реализации. Топики, роли и интервалы основаны на ТЗ. Имена полей, коды ошибок, QoS и служебные поля ниже — проект интерфейса.

## Адресация и доставка

Mosquitto обслуживает несколько контроллеров. Префикс каждого устройства — `flora32/<device_id>/`, например `flora32/17/`. В проекте протокола device_id — положительное целое без ведущих нулей в топике, MQTT Client ID — flora32-17 для номера 17. Номер задаётся при первичной прошивке отдельно от приложения. Сервер учитывает выданные номера и не допускает повторного назначения другому контроллеру. MAC служит диагностическим атрибутом. Внешний номер зоны n — целое от 1 до текущего zone_count. FastAPI подписывается на состояния и отправляет команды. Источник подтверждённых настроек — ESP32.

JSON UTF‑8, кроме текстового availability. Секреты не публикуются. Неизвестные или недостоверные показания передаются как null с признаком недостоверности. Для времени использовать UTC, при отсутствии синхронизации передавать uptime_sec и time_synced=false.

| Топик после префикса | Отправитель | Когда | QoS / Retain |
|---|---|---|---|
| availability | ESP32 / Last Will | online при подключении, offline при отключении | 1 / да |
| system/info | ESP32 | При подключении и смене версии | 1 / да |
| system/state | ESP32 | 60 с и при смене режима | 0 / нет |
| system/settings | ESP32 | Подключение и изменение | 1 / да |
| climate/state | ESP32 | 30 с | 0 / нет |
| water/state | ESP32 | 30 с и изменение статуса | 0 / нет |
| pump/state | ESP32 | Каждую секунду работы и при переключении | 0 / нет |
| zones/n/state | ESP32 | 30 с и при переключении клапана или фазы | 0 / нет |
| zones/n/settings, water/settings, pump/settings | ESP32 | Подключение и изменение | 1 / да |
| system/settings/set, zones/n/settings/set, water/settings/set, pump/settings/set | Сервер | Запрос изменения полей | 1 / нет |
| system/command, zones/n/command, zones/n/calibration | Сервер | Команда | 1 / нет |
| events | ESP32 | Немедленно, включая старт и остановку полива, шаги калибровки и OTA | 1 / нет |
| alarms | ESP32 | Полный список активных аварий при подключении и изменении, пустой массив при снятии последней | 1 / да |
| response | ESP32 | Результат каждого запроса | 1 / нет |

Интервалы настраиваемые. При подключении заново отправить полные настройки и снимки состояния. При уменьшении N очистить retained-настройки выбывших грядок пустой retained-публикацией, при отсутствии сети выполнить очистку при подключении. Сервер удаляет неактуальные грядки из текущего представления по zone_count, историю сохраняет. Home Assistant сможет читать отдельные поля JSON через [value_template](https://www.home-assistant.io/integrations/sensor.mqtt/). Discovery отложен.

## Обмен настройками

Предлагается собственная revision для каждого набора настроек. Запрос содержит request_id, ожидаемую revision и только изменяемые поля settings. Контроллер сериализует операции MQTT и Serial. При конфликте сервер перечитывает актуальное состояние. Невалидный запрос не меняет ни одного поля. Применять весь корректный набор сразу по [правилам ТЗ](SPECIFICATION.md), включая действующие таймеры и алгоритм. Успех подтверждать после применения и проверки записи.

Пример изменения числа зон на `flora32/17/system/settings/set`. Уменьшение с 4 до 2 уничтожает настройки и калибровку грядок 3 и 4. Интерфейс сервера должен показать это последствие перед отправкой.

```json
{"request_id":"g01-1244","revision":12,"settings":{"zone_count":2}}
```

Ответ в `response` после подтверждённой записи и применения. Дополнительно опубликовать полный system/settings.

```json
{"request_id":"g01-1244","success":true,"revision":13,"error":null}
```

Пример изменения первой грядки в `zones/1/settings/set`.

```json
{"request_id":"g01-1245","revision":7,"settings":{"name":"Томаты","moisture_start":35,"moisture_end":75,"cooldown_sec":900}}
```

Пример ответа на запрос с устаревшей ревизией.

```json
{"request_id":"g01-1246","success":false,"revision":8,"error":"REVISION_CONFLICT"}
```

Состав зонных настроек определён [в ТЗ](SPECIFICATION.md). Калибровка не редактируется числовыми полями. Ревизию удалённой зоны нельзя повторно выдавать при создании грядки с тем же номером. Старый запрос не должен изменить новую грядку.

| Набор | Предлагаемые поля |
|---|---|
| system/settings | zone_count, led_brightness, valve_open_ms, valve_close_ms, zone_switch_ms, pump_restart_ms, poll_intervals_ms, publish_intervals_sec |
| water/settings | empty_distance_mm, full_distance_mm, warning_percent, stop_percent, resume_percent |
| pump/settings | min_current_ma, max_current_ma, critical_current_ma, off_max_current_ma, startup_ms, undercurrent_delay_ms, overcurrent_delay_ms, retry_delay_sec, retry_count |

## Телеметрия и диагностика

Пример сообщения в `zones/1/state` во время впитывания.

```json
{"zone":1,"enabled":true,"moisture":36,"raw":2452,"calibrated":true,"sensor_valid":true,"valve":false,"state":"SOAKING","failed_attempts":1,"cycle_watering_sec":120,"cooldown_remaining_sec":354,"alarm":null}
```

- system/info — device_id, название, MAC, версии платы, прошивки, протокола и формата NVS.
- system/state — mode, uptime_sec, reset_reason, wifi_rssi, wifi_reconnects, mqtt_reconnects, i2c_errors, dropped_messages, time_synced, cpu0_load, cpu1_load. Не передавать свободную RAM, минимальную RAM, наибольший блок и остатки стеков.
- climate/state — temperature_c, humidity_percent, valid.
- water/state — distance_mm, level_percent, valid, status. Объём в литрах только при известной геометрии.
- pump/state — running, current_ma, current_valid, active_zone, retry_count, alarm. Состояние команды на выходе не доказывает наличие потока.

## Команды

| Топик | Команды и аргументы |
|---|---|
| system/command | SET_MODE с mode AUTO, MANUAL или OFF. После перезагрузки и успешной диагностики всегда AUTO. EMERGENCY_STOP, EMERGENCY_RESET, RESET_PUMP_FAULT, RESET_SETTINGS, FACTORY_RESET, OTA_UPDATE |
| zones/n/command | WATER_FOR с duration_sec, WATER_TO с target_percent, STOP, CLEAR_FAULT, RESET_ZONE, RESET_CALIBRATION. Новый допустимый запуск прерывает предыдущий ручной или автоматический полив с безопасным переключением |
| zones/n/command | SERVICE_OPEN, SERVICE_CLOSE, SERVICE_PUMP_ON, SERVICE_PUMP_OFF, SERVICE_KEEPALIVE. Требуют ограниченного срока действия и контроля связи |
| zones/n/calibration | BEGIN, DRY, WET, CANCEL. Ход и результат передавать с request_id, зоной, этапом, RAW и числом принятых измерений |

Пример запроса на ограниченный ручной полив в `zones/1/command`.

```json
{"request_id":"g01-1247","session_id":"boot17-link2","command":"WATER_FOR","duration_sec":45}
```

- У всех команд есть request_id. При повторе того же запроса вернуть известный результат без повторного действия. При том же ID и другом содержании сообщить конфликт. Для длительных операций разделять подтверждение приёма и итоговое событие.
- Retain для команд запрещён. Для защиты от старых запусков предлагается новая session_id при каждом подключении, опубликованная в system/info. Не исполнять команды пуска предыдущих сеансов, включая сообщения после перезагрузки. Аварийная остановка не зависит от времени NTP и ревизии настроек.
- Предлагаемые ошибки — INVALID_ZONE, INVALID_SETTINGS, REVISION_CONFLICT, NOT_CALIBRATED, DISABLED, BUSY, SAFETY_LOCK, STORAGE_ERROR, STORAGE_UNCERTAIN, STALE_SESSION. При неопределённом результате записи перечитать настройки до подтверждения успеха.
- RESET_ZONE отключает зону и сбрасывает её настройки, сохраняя калибровку. RESET_CALIBRATION удаляет только калибровку выбранной зоны. RESET_SETTINGS сохраняет число зон и калибровки, отключает зоны и сбрасывает настройки. FACTORY_RESET очищает все пользовательские данные и калибровки, возвращает четыре отключённые зоны. Во всех случаях сохраняются device_id и сетевые реквизиты.
- OTA_UPDATE содержит версию, идентификатор платы, адрес файла FastAPI, размер, контрольную сумму и подпись. Прогресс и результат — events. Подробности в [архитектуре](ARCHITECTURE.md).

## Контроль сервисной операции

Пример для грядки 2 контроллера 17 в топике flora32/17/zones/2/command. Предлагаемое имя команды подтверждения — SERVICE_KEEPALIVE.

```json
{"request_id":"hb-003","session_id":"boot17-link2","operation_id":"service-42","command":"SERVICE_KEEPALIVE"}
```

Сервер передаёт подтверждение каждые 5 с, только пока управляющий клиент активен. У каждого подтверждения новый request_id. Продлевается только текущая операция того же владельца, устройства, зоны и сессии. Дубликат и опоздавшее сообщение не продлевают и не запускают операцию.

Считать 15 с от начала или последнего принятого подтверждения и 120 с от начала операции по монотонным часам ESP32. Переключение насоса внутри той же операции не обнуляет общий срок. При первом из событий — разрыв связи, истечение любого срока, авария или STOP — выключить насос, закрыть клапан и завершить операцию. Опубликовать причину завершения при наличии связи. Наличие соединения с Mosquitto не заменяет подтверждение от клиента.
