// Kept apart from raylib code because windows.h and raylib.h clash.
#include "siren_hid.h"

#ifndef _WIN32
void siren::startHidPads() {}
#else
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <chrono>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "hid.lib")

namespace
{
    using namespace siren;

    struct Device
    {
        HANDLE h = INVALID_HANDLE_VALUE, event = nullptr;
        HIDP_CAPS caps{};

        ~Device()
        {
            if (h != INVALID_HANDLE_VALUE)
                CloseHandle(h);
            if (event)
                CloseHandle(event);
        }

        // Returns bytes moved, 0 on timeout, -1 when the device is gone.
        int transfer(bool write, uint8_t *data, DWORD size, DWORD timeoutMs)
        {
            OVERLAPPED o{};
            o.hEvent = event;
            ResetEvent(event);
            const BOOL ok = write ? WriteFile(h, data, size, nullptr, &o) : ReadFile(h, data, size, nullptr, &o);
            if (!ok && GetLastError() != ERROR_IO_PENDING)
                return -1;
            DWORD moved = 0;
            if (WaitForSingleObject(event, timeoutMs) != WAIT_OBJECT_0)
            {
                CancelIo(h);
                return GetOverlappedResult(h, &o, &moved, TRUE) ? int(moved) : 0; // wait: o must outlive the request
            }
            return GetOverlappedResult(h, &o, &moved, FALSE) ? int(moved) : -1;
        }
    };

    bool openDevice(const wchar_t *path, Device &d)
    {
        d.h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (d.h == INVALID_HANDLE_VALUE)
            return false;
        d.event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        PHIDP_PREPARSED_DATA prep = nullptr;
        if (!d.event || !HidD_GetPreparsedData(d.h, &prep))
            return false;
        const bool ok = HidP_GetCaps(prep, &d.caps) == HIDP_STATUS_SUCCESS;
        HidD_FreePreparsedData(prep);
        return ok;
    }

    // Paths look like \\?\hid#vid_057e&pid_2009#...
    std::vector<std::wstring> findDevices(const wchar_t *id)
    {
        std::vector<std::wstring> found;
        GUID guid;
        HidD_GetHidGuid(&guid);
        HDEVINFO set = SetupDiGetClassDevsW(&guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
        if (set == INVALID_HANDLE_VALUE)
            return found;
        SP_DEVICE_INTERFACE_DATA item{sizeof(item)};
        for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &guid, i, &item); ++i)
        {
            DWORD size = 0;
            SetupDiGetDeviceInterfaceDetailW(set, &item, nullptr, 0, &size, nullptr);
            std::vector<uint8_t> buffer(std::max<size_t>(size, sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)));
            auto *detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W *>(buffer.data());
            detail->cbSize = sizeof(*detail);
            if (!SetupDiGetDeviceInterfaceDetailW(set, &item, detail, size, nullptr, nullptr))
                continue;
            std::wstring path = detail->DevicePath;
            for (wchar_t &c : path)
                c = wchar_t(towlower(c));
            if (path.find(id) != std::wstring::npos)
                found.push_back(path);
        }
        SetupDiDestroyDeviceInfoList(set);
        return found;
    }

    void publish(HidKind kind, const HidState &s)
    {
        g_hidButtons = s.buttons;
        for (int i = 0; i < 4; ++i)
            g_hidAxes[i] = s.axes[i];
        g_hidKind = kind;
    }

    void runSwitch(const std::wstring &path)
    {
        Device d;
        // Bluetooth uses 49-byte reports and already works as a normal joystick.
        if (!openDevice(path.c_str(), d) || d.caps.OutputReportByteLength < 64)
            return;
        std::vector<uint8_t> in(d.caps.InputReportByteLength), out(d.caps.OutputReportByteLength);
        const bool awake = wakeSwitch(
            [&](const uint8_t *p, size_t n) {
                std::fill(out.begin(), out.end(), uint8_t(0));
                std::memcpy(out.data(), p, n);
                return d.transfer(true, out.data(), DWORD(out.size()), 100) > 0;
            },
            [&](uint8_t id) {
                for (int i = 0; i < 10; ++i)
                {
                    const int n = d.transfer(false, in.data(), DWORD(in.size()), 50);
                    if (n >= 2 && in[0] == 0x81 && in[1] == id)
                        return true;
                    if (n <= 0)
                        return false;
                }
                return false;
            });
        if (!awake)
            return;
        std::array<int, 4> centre{};
        HidState s;
        for (int silent = 0; silent < 10;)
        {
            const int n = d.transfer(false, in.data(), DWORD(in.size()), 200);
            if (n < 0)
                return;
            if (n > 0 && parseSwitch(in.data(), size_t(n), centre, s))
                publish(HidKind::SwitchPro, s), silent = 0;
            else
                ++silent;
        }
    }

    void runPs3(const std::wstring &path)
    {
        Device d;
        if (!openDevice(path.c_str(), d))
            return;
        std::vector<uint8_t> data(std::max<size_t>(64, d.caps.FeatureReportByteLength));
        HidState s;
        bool any = false;
        for (;;)
        {
            data[0] = 0;
            if (!HidD_GetFeature(d.h, data.data(), ULONG(data.size())) || !parsePs3(data.data(), data.size(), s))
                break;
            any = true;
            g_ps3NeedsDriver = false;
            publish(HidKind::Ps3, s);
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
        if (!any)
            g_ps3NeedsDriver = true;
    }

    void readerLoop()
    {
        for (;;)
        {
            for (const auto &p : findDevices(L"vid_057e&pid_2009"))
                runSwitch(p);
            const auto ps3 = findDevices(L"vid_054c&pid_0268");
            for (const auto &p : ps3)
                runPs3(p);
            if (ps3.empty())
                g_ps3NeedsDriver = false;
            publish(HidKind::None, {});
            std::this_thread::sleep_for(std::chrono::seconds(2));
        }
    }
}

void siren::startHidPads()
{
    static std::atomic<bool> started{false};
    if (!started.exchange(true))
        std::thread(readerLoop).detach(); // lives until the process exits
}
#endif
