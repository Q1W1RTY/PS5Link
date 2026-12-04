// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
#include <d3d12.h>
#include <dxgi.h>
#include <nvapi.h>

extern "C" __declspec(dllexport) int Ps5LinkReflexEnable(ID3D12Device *device)
{
    const auto initialized = NvAPI_Initialize();
    if(initialized != NVAPI_OK)
        return initialized;
    NV_SET_SLEEP_MODE_PARAMS options{};
    options.version = NV_SET_SLEEP_MODE_PARAMS_VER;
    options.bLowLatencyMode = NV_TRUE;
    // A Remote Play decode/render loop has no game simulation markers.
    const auto result = NvAPI_D3D_SetSleepMode(device, &options);
    if(result != NVAPI_OK)
        NvAPI_Unload();
    return result;
}

extern "C" __declspec(dllexport) int Ps5LinkReflexSleep(ID3D12Device *device)
{
    return NvAPI_D3D_Sleep(device);
}

extern "C" __declspec(dllexport) int Ps5LinkReflexStatus(ID3D12Device *device)
{
    NV_GET_SLEEP_STATUS_PARAMS status{};
    status.version = NV_GET_SLEEP_STATUS_PARAMS_VER;
    const auto result = NvAPI_D3D_GetSleepStatus(device, &status);
    return result == NVAPI_OK ? int(status.bLowLatencyMode) : int(result);
}

extern "C" __declspec(dllexport) void Ps5LinkReflexDisable(ID3D12Device *device)
{
    NV_SET_SLEEP_MODE_PARAMS options{};
    options.version = NV_SET_SLEEP_MODE_PARAMS_VER;
    NvAPI_D3D_SetSleepMode(device, &options);
    NvAPI_Unload();
}
