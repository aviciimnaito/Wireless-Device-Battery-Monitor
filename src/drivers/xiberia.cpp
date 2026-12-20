// XIBERIA K03S (36F9:C001) and cro ciris T7 (36F9:F008), UsagePage FF90:0001 (64-byte reports).
#include "drivers.h"

namespace {

constexpr USHORT kVid = 0x36F9;
constexpr USHORT kPidK03s = 0xC001;
constexpr USHORT kPidT7 = 0xF008;
constexpr int kTimeoutMs = 1000;

bool ParseK03s(const std::vector<BYTE>& r, DeviceStatus& s) {
    if (r.size() != 64 || r[0] != 0x55 || r[1] != 0x65 || r[2] > 100) return false;
    if (r[3] == 2) {
        s.percent = r[2];
        s.asleep = false;
        return true;
    }
    if (r[3] == 0 && r[2] > 1) {
        s.charging = true;
        s.asleep = false;
        return true;
    }
    return false;
}

bool ParseT7(const std::vector<BYTE>& r, DeviceStatus& s) {
    if (r.size() != 64 || r[0] != 0x55 || r[1] != 0x10) return false;
    // 动态实测 r[7] 随电量变化：96%->0x5f(95), 92%->0x5c(92)
    // r[5] 固定为 0x64(100)，不能用
    if (r[7] <= 100) {
        s.percent = r[7];
        s.asleep = false;
        return true;
    }
    return false;
}

} // namespace

void PollXiberia(PollContext& ctx) {
    // 1) cro ciris T7 (36F9:F008)
    if (!ctx.IsClaimed(kVid, kPidT7)) {
        for (const HidColl* c : ctx.Find(kVid, kPidT7, [](const HidColl& c) {
            return c.page() == 0xFF90 && c.usage() == 1 &&
                   c.inLen() == 64 && c.outLen() == 64;
        })) {
                        DeviceStatus s;
            s.key = L"xiberia:t7:f008";
            s.name = L"cro ciris T7";
            s.kind = DeviceKind::Headset;
            s.via = L"2.4 GHz receiver";
            s.asleep = false;   // 接收器在就正常显示，不灰显
            s.graceSec = 1800;

            HidDev d;
            if (d.Open(*c)) {
                d.Flush();
                std::vector<BYTE> request(64, 0), reply;
                request[0] = 0x55;
                request[1] = 0x65;
                request[2] = 0x00;

                for (int attempt = 0; attempt < 3; ++attempt) {
                    bool written = false;
                    int n = d.WriteAndRead(request, reply, kTimeoutMs, &written);
                    const auto deadline = GetTickCount64() + kTimeoutMs;

                    for (int count = 0; written && n > 0 && count < 16; ++count) {
                        if (ParseT7(reply, s)) break;
                        // 如果收到的是 55 65 回显，重新发一次查询
                        if (reply.size() >= 2 && reply[0] == 0x55 && reply[1] == 0x65) {
                            written = false;
                            n = d.WriteAndRead(request, reply, kTimeoutMs, &written);
                            continue;
                        }
                        const auto now = GetTickCount64();
                        if (now >= deadline || count == 15) break;
                        n = d.Read(reply, static_cast<int>(deadline - now));
                    }
                    if (s.percent >= 0) break;
                }
            }
            ctx.Add(s, kVid, kPidT7);
            return;
        }
    }

    // 2) XIBERIA K03S (36F9:C001)
    if (ctx.IsClaimed(kVid, kPidK03s)) return;
    for (const HidColl* c : ctx.Find(kVid, kPidK03s, [](const HidColl& c) {
        return c.iface == 0 && c.page() == 0xFF90 && c.usage() == 1 &&
               c.inLen() == 64 && c.outLen() == 64;
    })) {
        if (HidProduct(*c) != L"XIBERIA K03S Wireless 7.1") continue;
        DeviceStatus s;
        s.key = L"xiberia:k03s:c001";
        s.name = L"XIBERIA K03S Wireless 7.1";
        s.kind = DeviceKind::Headset;
        s.via = L"2.4 GHz receiver";
        s.asleep = true;
        s.graceSec = 1800;

        HidDev d;
        if (d.Open(*c)) {
            d.Flush();
            std::vector<BYTE> request(64, 0), reply;
            request[0] = 0x55;
            request[1] = 0x65;
            request[2] = 0x01;
            const auto deadline = GetTickCount64() + kTimeoutMs;
            bool written = false;
            int n = d.WriteAndRead(request, reply, kTimeoutMs, &written);
            for (int count = 0; written && n > 0 && count < 32; ++count) {
                if (ParseK03s(reply, s)) break;
                const auto now = GetTickCount64();
                if (now >= deadline || count == 31) break;
                n = d.Read(reply, static_cast<int>(deadline - now));
            }
        }
        ctx.Add(s, kVid, kPidK03s);
        return;
        
    }
}
