#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <string.h>
#include <wchar.h>
#include "MinHook.h"
#include <stdio.h>
#include <stdarg.h>
#include "winmm_fwd.h"
//static FILE* gLf = nullptr;
//static CRITICAL_SECTION gCs;
static CRITICAL_SECTION gApi;
static LONG gSeq = 0;
static LONG gSwp = 0;
static LONG gEcl = 0;
static LONG gPrs = 0;
static volatile LONGLONG gFv = 0;
static LONG bDevVt = 0;
static LONG bPrs = 0;
static bool bD12 = false;
static bool bDx = false;
static bool bCfs = false;
static bool bLlw = false;
static void* gEclA[8] = { nullptr };
static int gEclN = 0;
static ID3DBlob* gCsB = nullptr;
static ID3DBlob* gVsB = nullptr;
static ID3DBlob* gPsB = nullptr;
static ID3D12Fence* gFnc = nullptr;
static HANDLE gEv = nullptr;
static LONG gErr = 0;
static void errLog(const char* fmt, ...) {
    LONG n = InterlockedIncrement(&gErr);
    if (n > 20) return;
    FILE* f = nullptr;
    fopen_s(&f, "dx12_err.txt", "a");
    if (f) {
        va_list va;
        va_start(va, fmt);
        vfprintf(f, fmt, va);
        va_end(va);
        fprintf(f, "\n");
        fclose(f);
    }
}
static DXGI_FORMAT toTl(DXGI_FORMAT f);
static DXGI_FORMAT tlToDsv(DXGI_FORMAT f);
static DXGI_FORMAT tlToSrv(DXGI_FORMAT f);
typedef HRESULT(WINAPI* tD3Dc)(LPCVOID, SIZE_T, LPCSTR, const void*, void*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);
static void wrLog(const char* fmt, ...) {

}
static void initShd() {
    if (gCsB) return;
    HMODULE hDc = LoadLibraryW(L"d3dcompiler_47.dll");
    if (!hDc) return;
    auto fnC = (tD3Dc)GetProcAddress(hDc, "D3DCompile");
    if (!fnC) return;
    const char* sCs = "[numthreads(1,1,1)] void main() {}";
    const char* sVs = "float4 main() : SV_Position { return float4(0,0,0,0); }";
    const char* sPs = "float4 main() : SV_Target { return float4(0,0,0,1); }";
    fnC(sCs, strlen(sCs), nullptr, nullptr, nullptr, "main", "cs_5_0", 0, 0, &gCsB, nullptr);
    fnC(sVs, strlen(sVs), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &gVsB, nullptr);
    fnC(sPs, strlen(sPs), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, &gPsB, nullptr);
    wrLog("[SHD] cs=%p vs=%p ps=%p", gCsB, gVsB, gPsB);
}
static void hkOne(void* pTgt, void* pHk, void** ppOrig, const char* tag) {
    if (MH_CreateHook(pTgt, pHk, ppOrig) == MH_OK) {
        if (MH_EnableHook(pTgt) == MH_OK) {
            wrLog("[HK] %s @ %p", tag, pTgt);
        }
    }
}
typedef HRESULT(WINAPI* tCfs)(ID3D12Device*, D3D12_FEATURE, void*, UINT);
static tCfs oCfs = nullptr;
static HRESULT WINAPI hkCfs(ID3D12Device* pDev, D3D12_FEATURE ft, void* pData, UINT sz) {
    D3D_SHADER_MODEL rSm = (D3D_SHADER_MODEL)0;
    if (ft == D3D12_FEATURE_SHADER_MODEL && pData && sz >= sizeof(D3D12_FEATURE_DATA_SHADER_MODEL)) {
        rSm = ((D3D12_FEATURE_DATA_SHADER_MODEL*)pData)->HighestShaderModel;
    }

    HRESULT hr = oCfs(pDev, ft, pData, sz);

    if (ft == D3D12_FEATURE_FEATURE_LEVELS && pData && sz >= sizeof(D3D12_FEATURE_DATA_FEATURE_LEVELS)) {
        auto* pFl = (D3D12_FEATURE_DATA_FEATURE_LEVELS*)pData;
        if (FAILED(hr) || pFl->MaxSupportedFeatureLevel < D3D_FEATURE_LEVEL_12_1) {
            pFl->MaxSupportedFeatureLevel = D3D_FEATURE_LEVEL_12_1;
            hr = S_OK;
        }
    }
    else if (ft == D3D12_FEATURE_SHADER_MODEL && pData && sz >= sizeof(D3D12_FEATURE_DATA_SHADER_MODEL)) {
        auto* pSm = (D3D12_FEATURE_DATA_SHADER_MODEL*)pData;
        if (FAILED(hr) || pSm->HighestShaderModel < rSm) {
            pSm->HighestShaderModel = rSm;
            hr = S_OK;
        }
    }
    return hr;
}
typedef HRESULT(WINAPI* tCca)(ID3D12Device*, D3D12_COMMAND_LIST_TYPE, REFIID, void**);
static tCca oCca = nullptr;
static HRESULT WINAPI hkCca(ID3D12Device* pDev, D3D12_COMMAND_LIST_TYPE tp, REFIID riid, void** ppCa) {
    EnterCriticalSection(&gApi);
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    HRESULT hr = oCca(pDev, tp, riid, ppCa);
    HRESULT dr1 = FAILED(hr) ? pDev->GetDeviceRemovedReason() : S_OK;
    if (FAILED(hr) || dr1 != S_OK) {
        LONG seq = InterlockedIncrement(&gSeq);
        if (seq <= 15) wrLog("[CCA] seq=%ld hr=0x%08X dr0=0x%08X dr1=0x%08X", seq, hr, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
    return hr;
}
typedef HRESULT(WINAPI* tCdh)(ID3D12Device*, const D3D12_DESCRIPTOR_HEAP_DESC*, REFIID, void**);
static tCdh oCdh = nullptr;
static HRESULT WINAPI hkCdh(ID3D12Device* pDev, const D3D12_DESCRIPTOR_HEAP_DESC* pDesc, REFIID riid, void** ppDh) {
    EnterCriticalSection(&gApi);
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    HRESULT hr = oCdh(pDev, pDesc, riid, ppDh);
    HRESULT dr1 = FAILED(hr) ? pDev->GetDeviceRemovedReason() : S_OK;
    if (FAILED(hr) || dr1 != S_OK) {
        LONG seq = InterlockedIncrement(&gSeq);
        if (seq <= 15) wrLog("[CDH] seq=%ld hr=0x%08X dr0=0x%08X dr1=0x%08X", seq, hr, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
    return hr;
}
typedef void(WINAPI* tCcbv)(ID3D12Device*, const D3D12_CONSTANT_BUFFER_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE);
static tCcbv oCcbv = nullptr;
static void WINAPI hkCcbv(ID3D12Device* pDev, const D3D12_CONSTANT_BUFFER_VIEW_DESC* pD, D3D12_CPU_DESCRIPTOR_HANDLE h) {
    EnterCriticalSection(&gApi);
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    oCcbv(pDev, pD, h);
    HRESULT dr1 = pDev->GetDeviceRemovedReason();
    if (dr0 != S_OK || dr1 != S_OK) {
        LONG seq = InterlockedIncrement(&gSeq);
        if (seq <= 15) wrLog("[CBV] seq=%ld dr0=0x%08X dr1=0x%08X", seq, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
}
typedef void(WINAPI* tCsrv)(ID3D12Device*, ID3D12Resource*, const D3D12_SHADER_RESOURCE_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE);
static tCsrv oCsrv = nullptr;
static void WINAPI hkCsrv(ID3D12Device* pDev, ID3D12Resource* pR, const D3D12_SHADER_RESOURCE_VIEW_DESC* pD, D3D12_CPU_DESCRIPTOR_HANDLE h) {
    EnterCriticalSection(&gApi);
    D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
    D3D12_RESOURCE_DESC rd = {};
    const D3D12_SHADER_RESOURCE_VIEW_DESC* pUse = pD;
    if (pR) {
        rd = pR->GetDesc();
        if (!pD) {
            DXGI_FORMAT sf = tlToSrv(rd.Format);
            if (sf != rd.Format) {
                srv.Format = sf;
                srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                if (rd.SampleDesc.Count > 1) {
                    if (rd.DepthOrArraySize > 1) {
                        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMSARRAY;
                        srv.Texture2DMSArray.ArraySize = rd.DepthOrArraySize;
                    }
                    else srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMS;
                }
                else if (rd.DepthOrArraySize > 1) {
                    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
                    srv.Texture2DArray.MipLevels = rd.MipLevels;
                    srv.Texture2DArray.ArraySize = rd.DepthOrArraySize;
                }
                else {
                    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                    srv.Texture2D.MipLevels = rd.MipLevels;
                }
                pUse = &srv;
            }
        }
        else if (pD && (
            rd.Format == DXGI_FORMAT_BC1_UNORM || rd.Format == DXGI_FORMAT_BC1_UNORM_SRGB ||
            rd.Format == DXGI_FORMAT_BC2_UNORM || rd.Format == DXGI_FORMAT_BC2_UNORM_SRGB ||
            rd.Format == DXGI_FORMAT_BC3_UNORM || rd.Format == DXGI_FORMAT_BC3_UNORM_SRGB ||
            rd.Format == DXGI_FORMAT_BC7_UNORM || rd.Format == DXGI_FORMAT_BC7_UNORM_SRGB) &&
            rd.Format != pD->Format) {
            srv = *pD;
            srv.Format = rd.Format;
            pUse = &srv;
        }
    }
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    oCsrv(pDev, pR, pUse, h);
    HRESULT dr1 = pDev->GetDeviceRemovedReason();
    if (dr0 != S_OK || dr1 != S_OK) {
        errLog("[SRV] fmt=%d dfmt=%d dr0=0x%08X dr1=0x%08X", (int)rd.Format, pUse ? (int)pUse->Format : -1, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
}
typedef void(WINAPI* tCuav)(ID3D12Device*, ID3D12Resource*, ID3D12Resource*, const D3D12_UNORDERED_ACCESS_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE);
static tCuav oCuav = nullptr;
static void WINAPI hkCuav(ID3D12Device* pDev, ID3D12Resource* pR, ID3D12Resource* pC, const D3D12_UNORDERED_ACCESS_VIEW_DESC* pD, D3D12_CPU_DESCRIPTOR_HANDLE h) {
    EnterCriticalSection(&gApi);
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    oCuav(pDev, pR, pC, pD, h);
    HRESULT dr1 = pDev->GetDeviceRemovedReason();
    if (dr0 != S_OK || dr1 != S_OK) {
        D3D12_RESOURCE_DESC rd = {};
        if (pR) rd = pR->GetDesc();
        errLog("[UAV] fmt=%d dfmt=%d dr0=0x%08X dr1=0x%08X", (int)rd.Format, pD ? (int)pD->Format : -1, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
}
typedef void(WINAPI* tCrtv)(ID3D12Device*, ID3D12Resource*, const D3D12_RENDER_TARGET_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE);
static tCrtv oCrtv = nullptr;
static void WINAPI hkCrtv(ID3D12Device* pDev, ID3D12Resource* pR, const D3D12_RENDER_TARGET_VIEW_DESC* pD, D3D12_CPU_DESCRIPTOR_HANDLE h) {
    EnterCriticalSection(&gApi);
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    oCrtv(pDev, pR, pD, h);
    HRESULT dr1 = pDev->GetDeviceRemovedReason();
    if (dr0 != S_OK || dr1 != S_OK) {
        D3D12_RESOURCE_DESC rd = {};
        if (pR) rd = pR->GetDesc();
        errLog("[RTV] fmt=%d dfmt=%d dr0=0x%08X dr1=0x%08X", (int)rd.Format, pD ? (int)pD->Format : -1, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
}
typedef void(WINAPI* tCdsv)(ID3D12Device*, ID3D12Resource*, const D3D12_DEPTH_STENCIL_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE);
static tCdsv oCdsv = nullptr;
static void WINAPI hkCdsv(ID3D12Device* pDev, ID3D12Resource* pR, const D3D12_DEPTH_STENCIL_VIEW_DESC* pD, D3D12_CPU_DESCRIPTOR_HANDLE h) {
    EnterCriticalSection(&gApi);
    D3D12_DEPTH_STENCIL_VIEW_DESC dsv = {};
    const D3D12_DEPTH_STENCIL_VIEW_DESC* pUse = pD;
    if (pR && !pD) {
        D3D12_RESOURCE_DESC rd = pR->GetDesc();
        DXGI_FORMAT df = tlToDsv(rd.Format);
        if (df != rd.Format) {
            dsv.Format = df;
            if (rd.SampleDesc.Count > 1) {
                if (rd.DepthOrArraySize > 1) {
                    dsv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DMSARRAY;
                    dsv.Texture2DMSArray.ArraySize = rd.DepthOrArraySize;
                }
                else dsv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DMS;
            }
            else if (rd.DepthOrArraySize > 1) {
                dsv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
                dsv.Texture2DArray.ArraySize = rd.DepthOrArraySize;
            }
            else {
                dsv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
            }
            pUse = &dsv;
        }
    }
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    oCdsv(pDev, pR, pUse, h);
    HRESULT dr1 = pDev->GetDeviceRemovedReason();
    if (dr0 != S_OK || dr1 != S_OK) {
        LONG seq = InterlockedIncrement(&gSeq);
        if (seq <= 15) wrLog("[DSV] seq=%ld dr0=0x%08X dr1=0x%08X", seq, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
}
typedef void(WINAPI* tCsmp)(ID3D12Device*, const D3D12_SAMPLER_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE);
static tCsmp oCsmp = nullptr;
static void WINAPI hkCsmp(ID3D12Device* pDev, const D3D12_SAMPLER_DESC* pD, D3D12_CPU_DESCRIPTOR_HANDLE h) {
    EnterCriticalSection(&gApi);
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    oCsmp(pDev, pD, h);
    HRESULT dr1 = pDev->GetDeviceRemovedReason();
    if (dr0 != S_OK || dr1 != S_OK) {
        LONG seq = InterlockedIncrement(&gSeq);
        if (seq <= 15) wrLog("[SMP] seq=%ld dr0=0x%08X dr1=0x%08X", seq, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
}
typedef void(WINAPI* tCd)(ID3D12Device*, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, const UINT*, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, const UINT*, D3D12_DESCRIPTOR_HEAP_TYPE);
static tCd oCd = nullptr;
static void WINAPI hkCd(ID3D12Device* pDev, UINT nD, const D3D12_CPU_DESCRIPTOR_HANDLE* pDs, const UINT* pDsz, UINT nS, const D3D12_CPU_DESCRIPTOR_HANDLE* pSs, const UINT* pSsz, D3D12_DESCRIPTOR_HEAP_TYPE tp) {
    EnterCriticalSection(&gApi);
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    oCd(pDev, nD, pDs, pDsz, nS, pSs, pSsz, tp);
    HRESULT dr1 = pDev->GetDeviceRemovedReason();
    if (dr0 != S_OK || dr1 != S_OK) {
        LONG seq = InterlockedIncrement(&gSeq);
        if (seq <= 15) wrLog("[CD] seq=%ld dr0=0x%08X dr1=0x%08X", seq, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
}
typedef void(WINAPI* tCds)(ID3D12Device*, UINT, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_DESCRIPTOR_HEAP_TYPE);
static tCds oCds = nullptr;
static void WINAPI hkCds(ID3D12Device* pDev, UINT nD, D3D12_CPU_DESCRIPTOR_HANDLE d, D3D12_CPU_DESCRIPTOR_HANDLE s, D3D12_DESCRIPTOR_HEAP_TYPE tp) {
    EnterCriticalSection(&gApi);
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    oCds(pDev, nD, d, s, tp);
    HRESULT dr1 = pDev->GetDeviceRemovedReason();
    if (dr0 != S_OK || dr1 != S_OK) {
        LONG seq = InterlockedIncrement(&gSeq);
        if (seq <= 15) wrLog("[CDS] seq=%ld dr0=0x%08X dr1=0x%08X", seq, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
}
typedef HRESULT(WINAPI* tCrr)(ID3D12Device*, const D3D12_RESOURCE_DESC*, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE*, REFIID, void**);
static tCrr oCrr = nullptr;
static HRESULT WINAPI hkCrr(ID3D12Device* pDev, const D3D12_RESOURCE_DESC* pRd, D3D12_RESOURCE_STATES st, const D3D12_CLEAR_VALUE* pCv, REFIID riid, void** ppRes) {
    EnterCriticalSection(&gApi);
    D3D12_RESOURCE_DESC rd2 = {};
    const D3D12_RESOURCE_DESC* pUse = pRd;
    if (pRd && !(pRd->Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE)) {
        DXGI_FORMAT nf = toTl(pRd->Format);
        if (nf != pRd->Format) {
            rd2 = *pRd;
            rd2.Format = nf;
            pUse = &rd2;
        }
    }
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    HRESULT hr = oCrr(pDev, pUse, st, pCv, riid, ppRes);
    HRESULT dr1 = FAILED(hr) ? pDev->GetDeviceRemovedReason() : S_OK;
    if (FAILED(hr) || dr1 != S_OK) {
        LONG seq = InterlockedIncrement(&gSeq);
        if (seq <= 15) wrLog("[CRR] seq=%ld hr=0x%08X dr0=0x%08X dr1=0x%08X", seq, hr, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
    return hr;
}
typedef HRESULT(WINAPI* tMr)(ID3D12Device*, UINT, ID3D12Pageable* const*);
static tMr oMr = nullptr;
static HRESULT WINAPI hkMr(ID3D12Device* pDev, UINT nObj, ID3D12Pageable* const* ppObj) {
    EnterCriticalSection(&gApi);
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    HRESULT hr = oMr(pDev, nObj, ppObj);
    HRESULT dr1 = pDev->GetDeviceRemovedReason();
    if (FAILED(hr) || dr0 != S_OK || dr1 != S_OK) {
        errLog("[MR] n=%u hr=0x%08X dr0=0x%08X dr1=0x%08X", nObj, hr, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
    return hr;
}
typedef HRESULT(WINAPI* tEvt)(ID3D12Device*, UINT, ID3D12Pageable* const*);
static tEvt oEvt = nullptr;
static HRESULT WINAPI hkEvt(ID3D12Device* pDev, UINT nObj, ID3D12Pageable* const* ppObj) {
    EnterCriticalSection(&gApi);
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    HRESULT hr = oEvt(pDev, nObj, ppObj);
    HRESULT dr1 = FAILED(hr) ? pDev->GetDeviceRemovedReason() : S_OK;
    if (FAILED(hr) || dr1 != S_OK) {
        LONG seq = InterlockedIncrement(&gSeq);
        if (seq <= 15) wrLog("[EVT] seq=%ld hr=0x%08X dr0=0x%08X dr1=0x%08X", seq, hr, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
    return hr;
}
typedef HRESULT(WINAPI* tCfnc)(ID3D12Device*, UINT64, D3D12_FENCE_FLAGS, REFIID, void**);
static tCfnc oCfnc = nullptr;
static HRESULT WINAPI hkCfnc(ID3D12Device* pDev, UINT64 iv, D3D12_FENCE_FLAGS flg, REFIID riid, void** ppF) {
    EnterCriticalSection(&gApi);
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    HRESULT hr = oCfnc(pDev, iv, flg, riid, ppF);
    HRESULT dr1 = FAILED(hr) ? pDev->GetDeviceRemovedReason() : S_OK;
    if (FAILED(hr) || dr1 != S_OK) {
        LONG seq = InterlockedIncrement(&gSeq);
        if (seq <= 15) wrLog("[FNC] seq=%ld hr=0x%08X dr0=0x%08X dr1=0x%08X", seq, hr, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
    return hr;
}
typedef HRESULT(WINAPI* tCgps)(ID3D12Device*, const D3D12_GRAPHICS_PIPELINE_STATE_DESC*, REFIID, void**);
static tCgps oCgps = nullptr;
static HRESULT WINAPI hkCgps(ID3D12Device* pDev, const D3D12_GRAPHICS_PIPELINE_STATE_DESC* pDesc, REFIID riid, void** ppPso) {
    EnterCriticalSection(&gApi);
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    HRESULT hr = oCgps(pDev, pDesc, riid, ppPso);
    if (FAILED(hr) && pDesc && pDesc->pRootSignature && gVsB && gPsB) {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC d = *pDesc;
        d.VS = { gVsB->GetBufferPointer(), gVsB->GetBufferSize() };
        d.PS = { gPsB->GetBufferPointer(), gPsB->GetBufferSize() };
        d.DS = { nullptr, 0 };
        d.HS = { nullptr, 0 };
        d.GS = { nullptr, 0 };
        d.CachedPSO = { nullptr, 0 };
        d.Flags = D3D12_PIPELINE_STATE_FLAG_NONE;
        hr = oCgps(pDev, &d, riid, ppPso);
    }
    HRESULT dr1 = pDev->GetDeviceRemovedReason();
    if (FAILED(hr) || dr0 != S_OK || dr1 != S_OK) {
        errLog("[GPS] hr=0x%08X dr0=0x%08X dr1=0x%08X", hr, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
    return hr;
}
typedef HRESULT(WINAPI* tCcps)(ID3D12Device*, const D3D12_COMPUTE_PIPELINE_STATE_DESC*, REFIID, void**);
static tCcps oCcps = nullptr;
static HRESULT WINAPI hkCcps(ID3D12Device* pDev, const D3D12_COMPUTE_PIPELINE_STATE_DESC* pDesc, REFIID riid, void** ppPso) {
    EnterCriticalSection(&gApi);
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    HRESULT hr = oCcps(pDev, pDesc, riid, ppPso);
    if (FAILED(hr) && pDesc && pDesc->pRootSignature && gCsB) {
        D3D12_COMPUTE_PIPELINE_STATE_DESC d = *pDesc;
        d.CS = { gCsB->GetBufferPointer(), gCsB->GetBufferSize() };
        d.CachedPSO = { nullptr, 0 };
        d.Flags = D3D12_PIPELINE_STATE_FLAG_NONE;
        hr = oCcps(pDev, &d, riid, ppPso);
    }
    HRESULT dr1 = pDev->GetDeviceRemovedReason();
    if (FAILED(hr) || dr0 != S_OK || dr1 != S_OK) {
        errLog("[CPS] hr=0x%08X dr0=0x%08X dr1=0x%08X", hr, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
    return hr;
}
typedef HRESULT(WINAPI* tCcl)(ID3D12Device*, UINT, D3D12_COMMAND_LIST_TYPE, ID3D12CommandAllocator*, ID3D12PipelineState*, REFIID, void**);
static tCcl oCcl = nullptr;
static HRESULT WINAPI hkCcl(ID3D12Device* pDev, UINT nm, D3D12_COMMAND_LIST_TYPE tp, ID3D12CommandAllocator* pCa, ID3D12PipelineState* pPso, REFIID riid, void** ppCl) {
    EnterCriticalSection(&gApi);
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    HRESULT hr = oCcl(pDev, nm, tp, pCa, pPso, riid, ppCl);
    HRESULT dr1 = FAILED(hr) ? pDev->GetDeviceRemovedReason() : S_OK;
    if (FAILED(hr) || dr1 != S_OK) {
        LONG seq = InterlockedIncrement(&gSeq);
        if (seq <= 15) wrLog("[CCL] seq=%ld hr=0x%08X dr0=0x%08X dr1=0x%08X", seq, hr, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
    return hr;
}
typedef HRESULT(WINAPI* tChp)(ID3D12Device*, const D3D12_HEAP_DESC*, REFIID, void**);
static tChp oChp = nullptr;
static HRESULT WINAPI hkChp(ID3D12Device* pDev, const D3D12_HEAP_DESC* pDesc, REFIID riid, void** ppHp) {
    EnterCriticalSection(&gApi);
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    HRESULT hr = oChp(pDev, pDesc, riid, ppHp);
    HRESULT dr1 = pDev->GetDeviceRemovedReason();
    if (FAILED(hr) || dr0 != S_OK || dr1 != S_OK) {
        errLog("[HP] sz=%llu hr=0x%08X dr0=0x%08X dr1=0x%08X", pDesc ? (unsigned long long)pDesc->SizeInBytes : 0ULL, hr, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
    return hr;
}
typedef HRESULT(WINAPI* tCcr)(ID3D12Device*, const D3D12_HEAP_PROPERTIES*, D3D12_HEAP_FLAGS, const D3D12_RESOURCE_DESC*, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE*, REFIID, void**);
static tCcr oCcr = nullptr;
static HRESULT WINAPI hkCcr(ID3D12Device* pDev, const D3D12_HEAP_PROPERTIES* pHp, D3D12_HEAP_FLAGS flg, const D3D12_RESOURCE_DESC* pRd, D3D12_RESOURCE_STATES st, const D3D12_CLEAR_VALUE* pCv, REFIID riid, void** ppRes) {
    EnterCriticalSection(&gApi);
    D3D12_RESOURCE_DESC rd2 = {};
    const D3D12_RESOURCE_DESC* pUse = pRd;
    if (pRd && !(pRd->Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE)) {
        DXGI_FORMAT nf = toTl(pRd->Format);
        if (nf != pRd->Format) {
            rd2 = *pRd;
            rd2.Format = nf;
            pUse = &rd2;
        }
    }
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    HRESULT hr = oCcr(pDev, pHp, flg, pUse, st, pCv, riid, ppRes);
    HRESULT dr1 = pDev->GetDeviceRemovedReason();
    if (FAILED(hr) || dr0 != S_OK || dr1 != S_OK) {
        errLog("[CCR] w=%llu h=%u fmt=%d hr=0x%08X dr0=0x%08X dr1=0x%08X",
            pUse ? (unsigned long long)pUse->Width : 0ULL, pUse ? (unsigned)pUse->Height : 0, pUse ? (int)pUse->Format : -1, hr, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
    return hr;
}
typedef HRESULT(WINAPI* tCpr)(ID3D12Device*, ID3D12Heap*, UINT64, const D3D12_RESOURCE_DESC*, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE*, REFIID, void**);
static tCpr oCpr = nullptr;
static HRESULT WINAPI hkCpr(ID3D12Device* pDev, ID3D12Heap* pHp, UINT64 off, const D3D12_RESOURCE_DESC* pRd, D3D12_RESOURCE_STATES st, const D3D12_CLEAR_VALUE* pCv, REFIID riid, void** ppRes) {
    EnterCriticalSection(&gApi);
    D3D12_RESOURCE_DESC rd2 = {};
    const D3D12_RESOURCE_DESC* pUse = pRd;
    if (pRd && !(pRd->Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE)) {
        DXGI_FORMAT nf = toTl(pRd->Format);
        if (nf != pRd->Format) {
            rd2 = *pRd;
            rd2.Format = nf;
            pUse = &rd2;
        }
    }
    HRESULT dr0 = pDev->GetDeviceRemovedReason();
    HRESULT hr = oCpr(pDev, pHp, off, pUse, st, pCv, riid, ppRes);
    HRESULT dr1 = pDev->GetDeviceRemovedReason();
    if (FAILED(hr) || dr0 != S_OK || dr1 != S_OK) {
        errLog("[CPR] w=%llu h=%u fmt=%d hr=0x%08X dr0=0x%08X dr1=0x%08X",
            pUse ? (unsigned long long)pUse->Width : 0ULL, pUse ? (unsigned)pUse->Height : 0, pUse ? (int)pUse->Format : -1, hr, dr0, dr1);
    }
    LeaveCriticalSection(&gApi);
    return hr;
}
typedef void(WINAPI* tEcl)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
static tEcl oEcl = nullptr;
static DXGI_FORMAT toTl(DXGI_FORMAT f) {
    if (f == DXGI_FORMAT_D32_FLOAT_S8X24_UINT) return DXGI_FORMAT_R32G8X24_TYPELESS;
    if (f == DXGI_FORMAT_D32_FLOAT) return DXGI_FORMAT_R32_TYPELESS;
    if (f == DXGI_FORMAT_D24_UNORM_S8_UINT) return DXGI_FORMAT_R24G8_TYPELESS;
    if (f == DXGI_FORMAT_D16_UNORM) return DXGI_FORMAT_R16_TYPELESS;
    return f;
}
static DXGI_FORMAT tlToDsv(DXGI_FORMAT f) {
    if (f == DXGI_FORMAT_R32G8X24_TYPELESS) return DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    if (f == DXGI_FORMAT_R32_TYPELESS) return DXGI_FORMAT_D32_FLOAT;
    if (f == DXGI_FORMAT_R24G8_TYPELESS) return DXGI_FORMAT_D24_UNORM_S8_UINT;
    if (f == DXGI_FORMAT_R16_TYPELESS) return DXGI_FORMAT_D16_UNORM;
    return f;
}
static DXGI_FORMAT tlToSrv(DXGI_FORMAT f) {
    if (f == DXGI_FORMAT_R32G8X24_TYPELESS) return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    if (f == DXGI_FORMAT_R32_TYPELESS) return DXGI_FORMAT_R32_FLOAT;
    if (f == DXGI_FORMAT_R24G8_TYPELESS) return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    if (f == DXGI_FORMAT_R16_TYPELESS) return DXGI_FORMAT_R16_UNORM;
    return f;
}
static void WINAPI hkEcl(ID3D12CommandQueue* pQ, UINT nCl, ID3D12CommandList* const* ppCl) {
    EnterCriticalSection(&gApi);
    ID3D12Device* pDev = nullptr;
    HRESULT dr0 = S_OK, dr1 = S_OK;
    if (SUCCEEDED(pQ->GetDevice(__uuidof(ID3D12Device), (void**)&pDev)) && pDev) {
        dr0 = pDev->GetDeviceRemovedReason();
    }
    oEcl(pQ, nCl, ppCl);
    if (pDev) {
        dr1 = pDev->GetDeviceRemovedReason();
        if (dr0 != S_OK || dr1 != S_OK) {
            errLog("[ECL] tp=%d dr0=0x%08X dr1=0x%08X", (int)pQ->GetDesc().Type, dr0, dr1);
        }
        pDev->Release();
    }
    LeaveCriticalSection(&gApi);
}
typedef HRESULT(WINAPI* tCcq)(ID3D12Device*, const D3D12_COMMAND_QUEUE_DESC*, REFIID, void**);
static tCcq oCcq = nullptr;
static HRESULT WINAPI hkCcq(ID3D12Device* pDev, const D3D12_COMMAND_QUEUE_DESC* pDesc, REFIID riid, void** ppQ) {
    EnterCriticalSection(&gApi);
    HRESULT hr = oCcq(pDev, pDesc, riid, ppQ);
    if (SUCCEEDED(hr) && ppQ && *ppQ) {
        void** vTbl = *(void***)(*ppQ);
        void* pEcl = vTbl[10];
        bool fnd = false;
        for (int i = 0; i < gEclN; i++) {
            if (gEclA[i] == pEcl) { fnd = true; break; }
        }
        wrLog("[CCQ] tp=%d ecl=%p new=%d", pDesc ? (int)pDesc->Type : -1, pEcl, !fnd);
        if (!fnd && gEclN < 8) {
            gEclA[gEclN++] = pEcl;
            tEcl tmp = nullptr;
            if (MH_CreateHook(pEcl, &hkEcl, (void**)&tmp) == MH_OK && MH_EnableHook(pEcl) == MH_OK) {
                if (!oEcl) oEcl = tmp;
                wrLog("[HK] ECL#%d @ %p", gEclN, pEcl);
            }
        }
    }
    LeaveCriticalSection(&gApi);
    return hr;
}
typedef HRESULT(WINAPI* tPrs)(IDXGISwapChain*, UINT, UINT);
static tPrs oPrs = nullptr;
static HRESULT WINAPI hkPrs(IDXGISwapChain* pSc, UINT syn, UINT flg) {
    EnterCriticalSection(&gApi);
    ID3D12Device* pDev = nullptr;
    HRESULT dr0 = S_OK, dr1 = S_OK;
    if (SUCCEEDED(pSc->GetDevice(__uuidof(ID3D12Device), (void**)&pDev)) && pDev) {
        dr0 = pDev->GetDeviceRemovedReason();
    }
    HRESULT hr = oPrs(pSc, syn, flg);
    if (pDev) {
        dr1 = pDev->GetDeviceRemovedReason();
        if (FAILED(hr) || dr0 != S_OK || dr1 != S_OK) {
            errLog("[PRS] hr=0x%08X dr0=0x%08X dr1=0x%08X", hr, dr0, dr1);
        }
        pDev->Release();
    }
    LeaveCriticalSection(&gApi);
    return hr;
}
typedef HRESULT(WINAPI* tCsc)(IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*, IDXGIOutput*, IDXGISwapChain1**);
static tCsc oCsc = nullptr;
static HRESULT WINAPI hkCsc(IDXGIFactory2* pFac, IUnknown* pDev, HWND hWnd, const DXGI_SWAP_CHAIN_DESC1* pD, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* pFs, IDXGIOutput* pOut, IDXGISwapChain1** ppSc) {
    HRESULT hr = oCsc(pFac, pDev, hWnd, pD, pFs, pOut, ppSc);
    wrLog("[CSC] hr=0x%08X", hr);
    if (SUCCEEDED(hr) && ppSc && *ppSc && InterlockedCompareExchange(&bPrs, 1, 0) == 0) {
        void** vTbl = *(void***)(*ppSc);
        hkOne(vTbl[8], &hkPrs, (void**)&oPrs, "PRS");
    }
    return hr;
}
static void hkDevVt(ID3D12Device* pDev) {
    if (!pDev || InterlockedCompareExchange(&bDevVt, 1, 0) != 0) return;
    initShd();
    void** vTbl = *(void***)pDev;
    if (!bCfs) {
        bCfs = true;
        hkOne(vTbl[13], &hkCfs, (void**)&oCfs, "CFS");
    }
    hkOne(vTbl[8], &hkCcq, (void**)&oCcq, "CCQ");
    hkOne(vTbl[9], &hkCca, (void**)&oCca, "CCA");
    hkOne(vTbl[10], &hkCgps, (void**)&oCgps, "GPS");
    hkOne(vTbl[11], &hkCcps, (void**)&oCcps, "CPS");
    hkOne(vTbl[12], &hkCcl, (void**)&oCcl, "CCL");
    hkOne(vTbl[14], &hkCdh, (void**)&oCdh, "CDH");
    hkOne(vTbl[17], &hkCcbv, (void**)&oCcbv, "CBV");
    hkOne(vTbl[18], &hkCsrv, (void**)&oCsrv, "SRV");
    hkOne(vTbl[19], &hkCuav, (void**)&oCuav, "UAV");
    hkOne(vTbl[20], &hkCrtv, (void**)&oCrtv, "RTV");
    hkOne(vTbl[21], &hkCdsv, (void**)&oCdsv, "DSV");
    hkOne(vTbl[22], &hkCsmp, (void**)&oCsmp, "SMP");
    hkOne(vTbl[27], &hkCcr, (void**)&oCcr, "CCR");
    hkOne(vTbl[28], &hkChp, (void**)&oChp, "HP");
    hkOne(vTbl[29], &hkCpr, (void**)&oCpr, "CPR");
    hkOne(vTbl[30], &hkCrr, (void**)&oCrr, "CRR");
    hkOne(vTbl[34], &hkMr, (void**)&oMr, "MR");
    hkOne(vTbl[35], &hkEvt, (void**)&oEvt, "EVT");
    hkOne(vTbl[36], &hkCfnc, (void**)&oCfnc, "FNC");
    hkOne(vTbl[23], &hkCd, (void**)&oCd, "CD");
    hkOne(vTbl[24], &hkCds, (void**)&oCds, "CDS");
}
typedef HRESULT(WINAPI* tD12cd)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);
static tD12cd oD12cd = nullptr;
static HRESULT WINAPI hkD12cd(IUnknown* pAdp, D3D_FEATURE_LEVEL mFl, REFIID riid, void** ppDev) {
    HRESULT hr = oD12cd(pAdp, mFl, riid, ppDev);
    if (FAILED(hr) && mFl >= D3D_FEATURE_LEVEL_12_0) {
        D3D_FEATURE_LEVEL flArr[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
        for (auto fl : flArr) {
            hr = oD12cd(pAdp, fl, riid, ppDev);
            if (SUCCEEDED(hr)) break;
        }
    }
    if (SUCCEEDED(hr) && ppDev && *ppDev) {
        hkDevVt((ID3D12Device*)(*ppDev));
    }
    return hr;
}
static void tryD12(HMODULE hD12) {
    if (!hD12 || bD12) return;
    void* pFn = (void*)GetProcAddress(hD12, "D3D12CreateDevice");
    if (pFn && MH_CreateHook(pFn, &hkD12cd, (void**)&oD12cd) == MH_OK) {
        if (MH_EnableHook(pFn) == MH_OK) {
            bD12 = true;
            wrLog("[HK] D12CD @ %p", pFn);
        }
    }
}
static void tryDxgi(HMODULE hDx) {
    if (!hDx || bDx) return;
    typedef HRESULT(WINAPI* tCdf1)(REFIID, void**);
    auto pCdf1 = (tCdf1)GetProcAddress(hDx, "CreateDXGIFactory1");
    if (!pCdf1) return;
    IDXGIFactory2* pFac = nullptr;
    if (SUCCEEDED(pCdf1(__uuidof(IDXGIFactory2), (void**)&pFac)) && pFac) {
        void** vTbl = *(void***)pFac;
        bDx = true;
        hkOne(vTbl[15], &hkCsc, (void**)&oCsc, "CSC");
        pFac->Release();
    }
}
typedef HMODULE(WINAPI* tLlw)(LPCWSTR, HANDLE, DWORD);
static tLlw oLlw = nullptr;
static HMODULE WINAPI hkLlw(LPCWSTR lpFn, HANDLE hF, DWORD dwFlg) {
    HMODULE hMod = oLlw(lpFn, hF, dwFlg);
    if (hMod && lpFn) {
        if (wcsstr(lpFn, L"d3d12") || wcsstr(lpFn, L"D3D12")) tryD12(hMod);
        if (wcsstr(lpFn, L"dxgi") || wcsstr(lpFn, L"DXGI")) tryDxgi(hMod);
    }
    return hMod;
}
static DWORD WINAPI initTh(LPVOID) {
    wrLog("=== init pid=%lu ===", GetCurrentProcessId());
    if (MH_Initialize() != MH_OK) {
        wrLog("[ERR] MH_Initialize");
        return 1;
    }
    if (!bLlw) {
        HMODULE hKb = GetModuleHandleW(L"kernelbase.dll");
        if (!hKb) hKb = GetModuleHandleW(L"kernel32.dll");
        void* pFn = hKb ? (void*)GetProcAddress(hKb, "LoadLibraryExW") : nullptr;
        if (pFn && MH_CreateHook(pFn, &hkLlw, (void**)&oLlw) == MH_OK) {
            if (MH_EnableHook(pFn) == MH_OK) {
                bLlw = true;
                wrLog("[HK] LLW");
            }
        }
    }
    tryD12(GetModuleHandleW(L"d3d12.dll"));
    tryDxgi(GetModuleHandleW(L"dxgi.dll"));
    return 0;
}
BOOL APIENTRY DllMain(HMODULE hMod, DWORD rsn, LPVOID) {
    if (rsn == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hMod);
        wchar_t ePath[MAX_PATH] = { 0 };
        GetModuleFileNameW(NULL, ePath, MAX_PATH);
        if (wcsstr(ePath, L"tlou-ii") || wcsstr(ePath, L"TLOU-II")) {
            InitializeCriticalSection(&gApi);
            CreateThread(nullptr, 0, initTh, nullptr, 0, nullptr);
        }
    }
    return TRUE;
}