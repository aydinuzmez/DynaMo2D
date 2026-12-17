#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <cstdio>

using Microsoft::WRL::ComPtr;

static HRESULT probe_device(IDXGIAdapter1* adapter, const wchar_t* category) {
    DXGI_ADAPTER_DESC1 info{};
    const HRESULT desc = adapter->GetDesc1(&info);
    if (FAILED(desc)) {
        std::wprintf(L"%ls GetDesc1 hresult=0x%08lX\n", category, static_cast<unsigned long>(desc));
        return desc;
    }
    const HRESULT result = D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0,
                                              __uuidof(ID3D12Device), nullptr);
    std::wprintf(L"%ls name=\"%ls\" vendor=0x%04X device=0x%04X software=%u remote=%u dedicated_bytes=%llu d3d12_fl11_0=0x%08lX\n",
                 category, info.Description, info.VendorId, info.DeviceId,
                 (info.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) ? 1u : 0u,
                 (info.Flags & DXGI_ADAPTER_FLAG_REMOTE) ? 1u : 0u,
                 static_cast<unsigned long long>(info.DedicatedVideoMemory),
                 static_cast<unsigned long>(result));
    return result;
}

int main() {
    DWORD session{};
    if (ProcessIdToSessionId(GetCurrentProcessId(), &session)) {
        std::wprintf(L"process_session=%lu console_session=%lu\n", session, WTSGetActiveConsoleSessionId());
    }
    const HDESK desktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    const DWORD desktop_error = desktop ? ERROR_SUCCESS : GetLastError();
    std::wprintf(L"open_input_desktop=%u win32_error=%lu\n", desktop ? 1u : 0u, desktop_error);
    if (desktop) CloseDesktop(desktop);

    ComPtr<IDXGIFactory4> factory;
    const HRESULT initialized = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
    if (FAILED(initialized)) {
        std::wprintf(L"CreateDXGIFactory1 hresult=0x%08lX\n", static_cast<unsigned long>(initialized));
        return 1;
    }

    unsigned hardware = 0;
    unsigned adapters = 0;
    for (UINT index = 0;; ++index) {
        ComPtr<IDXGIAdapter1> adapter;
        const HRESULT enumerated = factory->EnumAdapters1(index, &adapter);
        if (enumerated == DXGI_ERROR_NOT_FOUND) break;
        if (FAILED(enumerated)) {
            std::wprintf(L"EnumAdapters1 hresult=0x%08lX\n", static_cast<unsigned long>(enumerated));
            return 2;
        }
        ++adapters;
        DXGI_ADAPTER_DESC1 info{};
        if (SUCCEEDED(probe_device(adapter.Get(), L"enumerated")) &&
            SUCCEEDED(adapter->GetDesc1(&info)) && !(info.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
            ++hardware;
        }
    }
    ComPtr<IDXGIAdapter1> warp;
    const HRESULT warp_result = factory->EnumWarpAdapter(IID_PPV_ARGS(&warp));
    if (SUCCEEDED(warp_result)) {
        probe_device(warp.Get(), L"explicit_warp");
    } else {
        std::wprintf(L"EnumWarpAdapter hresult=0x%08lX\n", static_cast<unsigned long>(warp_result));
    }
    std::wprintf(L"enumerated_adapters=%u non_software_d3d12_adapters=%u\n", adapters, hardware);
    return 0;
}
