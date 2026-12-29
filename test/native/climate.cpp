#include "ClimateData.h"
#include "Sht41.h"
#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (0)

int main() {
    const uint8_t reference[] = {0xBE, 0xEF};
    CHECK(Sht41::crc(reference) == 0x92);
    uint8_t frame[] = {0x66, 0x66, 0x93, 0x80, 0x00, 0xA2};
    float t = NAN, h = NAN;
    CHECK(Sht41::decode(frame, sizeof(frame), t, h));
    CHECK(fabsf(t - 25.0f) < 0.001f && fabsf(h - 56.5f) < 0.002f);
    CHECK(!Sht41::decode(frame, 5, t, h));
    for (auto& byte : frame) {
        byte ^= 1;
        CHECK(!Sht41::decode(frame, sizeof(frame), t, h));
        byte ^= 1;
    }
    const uint8_t dry[] = {0x66, 0x66, 0x93, 0, 0, 0x81};
    const uint8_t wet[] = {0x66, 0x66, 0x93, 0xFF, 0xFF, 0xAC};
    CHECK(Sht41::decode(dry, 6, t, h) && h == 0);
    CHECK(Sht41::decode(wet, 6, t, h) && h == 100);

    ClimateData data;
    CHECK(!data.valid() && !data.fault());
    data.accept(25, 50, 1000);
    CHECK(data.valid());
    data.reject();
    CHECK(!data.valid() && isnan(data.temperature) && isnan(data.humidity));
    CHECK(data.sampledAt == 1000 && data.errors == 1);
    data.reject();
    CHECK(!data.fault());
    data.accept(26, 51, 16000);
    CHECK(data.errors == 0 && data.valid());
    data.reject();
    data.reject();
    data.reject();
    CHECK(data.fault() && data.status == ClimateData::Status::Fault);
    for (int i = 0; i < 300; ++i) data.reject();
    CHECK(data.errors == 3 && data.fault());
    data.accept(24, 60, 2000000);
    CHECK(data.valid() && data.errors == 0 && !data.fault());
    return 0;
}
