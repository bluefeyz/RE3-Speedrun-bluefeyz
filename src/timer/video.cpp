/* Image du jeu (D3D11), enregistrement et lecture video, le tout dans l'image du jeu : aucune fenetre en plus.
   - Present de DXGI est intercepte : on garde une copie de la derniere image (menus en pause), on la donne a l'encodeur.
   - Enregistrement : H.264 + AAC en MP4 fragmente (un plantage ne perd que les dernieres secondes), encode par la carte
     graphique sur son propre appareil D3D11 et son propre fil : le jeu ne fait qu'une copie d'image.
   - Lecture : Media Foundation decode dans une texture, copiee dans l'image du jeu. */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mfmediaengine.h>
#include <mferror.h>
#include <codecapi.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <wrl/implements.h>
#include <stdio.h>
#include <vector>
using namespace Microsoft::WRL;
#define OK(x) SUCCEEDED(x)

extern "C" void img_rect(int w, int h, int *r);   /* re3timer.c : place de l'image du jeu dans la fenetre (x0 y0 x1 y1) */

typedef HRESULT (STDMETHODCALLTYPE *PresentFn)(IDXGISwapChain *, UINT, UINT);
static PresentFn o_present;
static IDXGISwapChain *g_sc;                    /* chaine d'images du jeu (non possedee) */
static ComPtr<ID3D11Texture2D> g_last;          /* derniere image affichee */
static D3D11_TEXTURE2D_DESC g_ld;
static bool rgba(DXGI_FORMAT f) { return f == DXGI_FORMAT_R8G8B8A8_UNORM || f == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || f == DXGI_FORMAT_R8G8B8A8_TYPELESS; }
static bool bgra(DXGI_FORMAT f) { return f == DXGI_FORMAT_B8G8R8A8_UNORM || f == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB || f == DXGI_FORMAT_B8G8R8A8_TYPELESS; }

/* texture partagee entre l'appareil du jeu et le notre, protegee par un verrou (cle 0) */
struct Shared {
    ComPtr<ID3D11Texture2D> ours, game; ComPtr<IDXGIKeyedMutex> mo, mg; UINT w = 0, h = 0; LONGLONG t = 0; bool full = false;
    bool make(ID3D11Device *od, ID3D11Device *gd, UINT W, UINT H, DXGI_FORMAT f) {
        D3D11_TEXTURE2D_DESC d = {}; ComPtr<IDXGIResource> r; HANDLE hs = 0;
        *this = Shared();
        d.Width = W; d.Height = H; d.MipLevels = d.ArraySize = 1; d.Format = f; d.SampleDesc.Count = 1;
        d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE; d.MiscFlags = D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
        if (!OK(od->CreateTexture2D(&d, 0, &ours)) || !OK(ours.As(&r)) || !OK(r->GetSharedHandle(&hs)) || !OK(gd->OpenSharedResource(hs, IID_PPV_ARGS(&game)))
            || !OK(ours.As(&mo)) || !OK(game.As(&mg))) { *this = Shared(); return false; }
        w = W; h = H; return true;
    }
};

static LONGLONG qpc100(void) {   /* horloge en 1/10 000 000 s, la meme que celle du son */
    LARGE_INTEGER f, t; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t);
    return t.QuadPart / f.QuadPart * 10000000 + t.QuadPart % f.QuadPart * 10000000 / f.QuadPart;
}
static bool make_device(ID3D11Device *gd, ComPtr<ID3D11Device> &dev, ComPtr<ID3D11DeviceContext> &ctx, ComPtr<IMFDXGIDeviceManager> &mgr) {
    ComPtr<IDXGIDevice> dd; ComPtr<IDXGIAdapter> ad; ComPtr<ID3D10Multithread> mt; UINT tok;
    if (!OK(gd->QueryInterface(IID_PPV_ARGS(&dd))) || !OK(dd->GetAdapter(&ad))) return false;
    if (!OK(D3D11CreateDevice(ad.Get(), D3D_DRIVER_TYPE_UNKNOWN, 0, D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT, 0, 0, D3D11_SDK_VERSION, &dev, 0, &ctx))) return false;
    if (OK(dev.As(&mt))) mt->SetMultithreadProtected(TRUE);
    return OK(MFCreateDXGIDeviceManager(&tok, &mgr)) && OK(mgr->ResetDevice(dev.Get(), tok));
}
static int mf_ok = -1;
static bool mf_init(void) {   /* Windows N sans Media Foundation : pas de video, le reste marche */
    if (mf_ok < 0) mf_ok = LoadLibraryA("mfplat.dll") && LoadLibraryA("mfreadwrite.dll") && OK(MFStartup(MF_VERSION, MFSTARTUP_LITE));
    return mf_ok > 0;
}

/* ---------- enregistrement ---------- */
#define NS 4
static struct Rec {
    CRITICAL_SECTION cs; HANDLE ev, th; volatile LONG on, stop, err, drop; wchar_t file[MAX_PATH]; int fps; LONGLONG t0;
    ComPtr<ID3D11Device> dev; ComPtr<ID3D11DeviceContext> ctx; ComPtr<IMFDXGIDeviceManager> mgr;
    Shared sl[NS]; int wr, rd; UINT ow, oh;
} R;

/* son du jeu seulement (pas le reste du PC) : capture par processus, Windows 10 2004 et plus ; sinon video muette */
class Activ : public RuntimeClass<RuntimeClassFlags<ClassicCom>, FtmBase, IActivateAudioInterfaceCompletionHandler> {
public:
    HANDLE ev = CreateEventW(0, 0, 0, 0); ComPtr<IAudioClient> c;
    ~Activ() { CloseHandle(ev); }
    STDMETHODIMP ActivateCompleted(IActivateAudioInterfaceAsyncOperation *op) {
        HRESULT hr = E_FAIL; ComPtr<IUnknown> u;
        if (OK(op->GetActivateResult(&hr, &u)) && OK(hr)) u.As(&c);
        SetEvent(ev); return S_OK;
    }
};
static const WAVEFORMATEX WF = { WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0 };
static ComPtr<IAudioCaptureClient> audio_open(ComPtr<IAudioClient> &cl) {
    AUDIOCLIENT_ACTIVATION_PARAMS ap = {}; PROPVARIANT pv = {}; ComPtr<IActivateAudioInterfaceAsyncOperation> op; ComPtr<IAudioCaptureClient> cc;
    ap.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    ap.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE; ap.ProcessLoopbackParams.TargetProcessId = GetCurrentProcessId();
    pv.vt = VT_BLOB; pv.blob.cbSize = sizeof ap; pv.blob.pBlobData = (BYTE *)&ap;
    ComPtr<Activ> h = Make<Activ>();
    if (!OK(ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), &pv, h.Get(), &op))) return cc;
    if (WaitForSingleObject(h->ev, 3000) || !h->c) return cc;
    cl = h->c;
    if (!OK(cl->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 2000000, 0, &WF, 0))
        || !OK(cl->GetService(IID_PPV_ARGS(&cc))) || !OK(cl->Start())) { cl.Reset(); cc.Reset(); }
    return cc;
}

static UINT quality_level = 55;   /* 0..100, mesure sur la 1re ruelle (feu, le pire cas) */
struct Enc {
    ComPtr<IMFSinkWriter> sw; DWORD vs = 0, as = 0; bool audio = false;
    ComPtr<IMFVideoSampleAllocatorEx> al; ComPtr<ID3D11VideoDevice> vd; ComPtr<ID3D11VideoContext> vc;
    ComPtr<ID3D11VideoProcessorEnumerator> en; ComPtr<ID3D11VideoProcessor> vp; UINT iw = 0, ih = 0;
    ComPtr<IMFSample> last, pend; LONGLONG tv = -1, na = 0;   /* derniere image ; dernier temps ecrit ; echantillons de son ecrits */

    HRESULT open(bool quality) {
        ComPtr<IMFAttributes> a, ep; ComPtr<IMFMediaType> o, i, ao, ai; HRESULT hr;
        sw.Reset(); al.Reset();
        MFCreateAttributes(&a, 5);
        a->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE); a->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
        a->SetUnknown(MF_SINK_WRITER_D3D_MANAGER, R.mgr.Get()); a->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_FMPEG4);
        if (!OK(hr = MFCreateSinkWriterFromURL(R.file, 0, a.Get(), &sw))) return hr;
        MFCreateMediaType(&o); o->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); o->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        o->SetUINT32(MF_MT_AVG_BITRATE, 3000000); o->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        o->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High); o->SetUINT32(MF_MT_MAX_KEYFRAME_SPACING, R.fps * 2);
        MFSetAttributeSize(o.Get(), MF_MT_FRAME_SIZE, R.ow, R.oh); MFSetAttributeRatio(o.Get(), MF_MT_FRAME_RATE, R.fps, 1); MFSetAttributeRatio(o.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        MFCreateMediaType(&i); i->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); i->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12); i->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(i.Get(), MF_MT_FRAME_SIZE, R.ow, R.oh); MFSetAttributeRatio(i.Get(), MF_MT_FRAME_RATE, R.fps, 1); MFSetAttributeRatio(i.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        MFCreateAttributes(&ep, 3);
        if (quality) { ep->SetUINT32(CODECAPI_AVEncCommonRateControlMode, eAVEncCommonRateControlMode_Quality); ep->SetUINT32(CODECAPI_AVEncCommonQuality, quality_level); }
        else { ep->SetUINT32(CODECAPI_AVEncCommonRateControlMode, eAVEncCommonRateControlMode_PeakConstrainedVBR); ep->SetUINT32(CODECAPI_AVEncCommonMeanBitRate, 3000000); ep->SetUINT32(CODECAPI_AVEncCommonMaxBitRate, 9000000); }
        if (!OK(hr = sw->AddStream(o.Get(), &vs)) || !OK(hr = sw->SetInputMediaType(vs, i.Get(), ep.Get()))) return hr;
        audio = false;
        MFCreateMediaType(&ao); ao->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio); ao->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
        ao->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16); ao->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000); ao->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2); ao->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 16000);
        MFCreateMediaType(&ai); MFInitMediaTypeFromWaveFormatEx(ai.Get(), &WF, sizeof WF);
        if (OK(sw->AddStream(ao.Get(), &as))) { if (!OK(hr = sw->SetInputMediaType(as, ai.Get(), 0))) return hr; audio = true; }
        if (!OK(hr = sw->BeginWriting())) return hr;
        if (!OK(hr = MFCreateVideoSampleAllocatorEx(IID_PPV_ARGS(&al))) || !OK(hr = al->SetDirectXManager(R.mgr.Get()))) return hr;
        ComPtr<IMFAttributes> aa; MFCreateAttributes(&aa, 1); aa->SetUINT32(MF_SA_D3D11_BINDFLAGS, D3D11_BIND_RENDER_TARGET);
        return al->InitializeSampleAllocatorEx(4, 24, aa.Get(), i.Get());
    }
    HRESULT convert(Shared &s, IMFSample *smp) {   /* image du jeu -> NV12 a la taille de la video, bandes noires si le format change */
        HRESULT hr; ComPtr<IMFMediaBuffer> mb; ComPtr<IMFDXGIBuffer> db; ComPtr<ID3D11Texture2D> t; UINT sub = 0;
        if (!vd) { if (!OK(hr = R.dev.As(&vd)) || !OK(hr = R.ctx.As(&vc))) return hr; }
        if (!vp || iw != s.w || ih != s.h) {
            D3D11_VIDEO_PROCESSOR_CONTENT_DESC c = {}; vp.Reset(); en.Reset();
            c.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE; c.InputFrameRate = c.OutputFrameRate = { (UINT)R.fps, 1 };
            c.InputWidth = s.w; c.InputHeight = s.h; c.OutputWidth = R.ow; c.OutputHeight = R.oh; c.Usage = D3D11_VIDEO_USAGE_OPTIMAL_QUALITY;
            if (!OK(hr = vd->CreateVideoProcessorEnumerator(&c, &en)) || !OK(hr = vd->CreateVideoProcessor(en.Get(), 0, &vp))) return hr;
            iw = s.w; ih = s.h;
            D3D11_VIDEO_PROCESSOR_COLOR_SPACE in = {}, out = {}; out.YCbCr_Matrix = 1; out.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;
            vc->VideoProcessorSetStreamColorSpace(vp.Get(), 0, &in); vc->VideoProcessorSetOutputColorSpace(vp.Get(), &out);
            vc->VideoProcessorSetStreamAutoProcessingMode(vp.Get(), 0, FALSE);
            LONG dw = (LONG)R.ow, dh = (LONG)R.oh;
            if ((LONGLONG)s.w * R.oh > (LONGLONG)s.h * R.ow) dh = (LONG)((LONGLONG)R.ow * s.h / s.w); else dw = (LONG)((LONGLONG)R.oh * s.w / s.h);
            RECT d = { ((LONG)R.ow - dw) / 2, ((LONG)R.oh - dh) / 2, 0, 0 }; d.right = d.left + dw; d.bottom = d.top + dh;
            vc->VideoProcessorSetStreamDestRect(vp.Get(), 0, TRUE, &d);
        }
        if (!OK(hr = smp->GetBufferByIndex(0, &mb)) || !OK(hr = mb.As(&db)) || !OK(hr = db->GetResource(IID_PPV_ARGS(&t)))) return hr;
        db->GetSubresourceIndex(&sub);
        D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC iv = {}; iv.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
        D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC ov = {}; D3D11_TEXTURE2D_DESC td; t->GetDesc(&td);
        if (td.ArraySize > 1) { ov.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2DARRAY; ov.Texture2DArray.FirstArraySlice = sub; ov.Texture2DArray.ArraySize = 1; }
        else ov.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
        ComPtr<ID3D11VideoProcessorInputView> pi; ComPtr<ID3D11VideoProcessorOutputView> po;
        if (!OK(hr = vd->CreateVideoProcessorInputView(s.ours.Get(), en.Get(), &iv, &pi)) || !OK(hr = vd->CreateVideoProcessorOutputView(t.Get(), en.Get(), &ov, &po))) return hr;
        if (s.mo->AcquireSync(0, 200) != S_OK) return E_FAIL;
        D3D11_VIDEO_PROCESSOR_STREAM st = {}; st.Enable = TRUE; st.pInputSurface = pi.Get();
        hr = vc->VideoProcessorBlt(vp.Get(), po.Get(), 0, 1, &st);
        s.mo->ReleaseSync(0);
        if (OK(hr)) { ComPtr<IMF2DBuffer> b2; DWORD n; if (OK(mb.As(&b2)) && OK(b2->GetContiguousLength(&n))) mb->SetCurrentLength(n); }
        return hr;
    }
    HRESULT video(IMFSample *s, LONGLONG t) {
        HRESULT hr = S_OK;
        if (t <= tv) t = tv + 1;
        /* une image d'attente : le MP4 fragmente garde la duree annoncee de la derniere image de chaque fragment ; fausse, elle etire l'image (3 %) et decale le son */
        if (pend) { pend->SetSampleDuration(t - tv); hr = sw->WriteSample(vs, pend.Get()); }
        tv = t; s->SetSampleTime(t); s->SetSampleDuration(10000000 / R.fps); pend = s;
        return hr;
    }
    HRESULT flush(void) { HRESULT hr = pend ? sw->WriteSample(vs, pend.Get()) : S_OK; pend.Reset(); return hr; }
    HRESULT repeat(LONGLONG t) {   /* jeu en pause ou en chargement : la meme image, pour que la video continue d'avancer */
        ComPtr<IMFSample> s; ComPtr<IMFMediaBuffer> a, b; ComPtr<IMFDXGIBuffer> da, db; ComPtr<ID3D11Texture2D> ta, tb; UINT ia, ib; HRESULT hr; DWORD n;
        if (!OK(hr = al->AllocateSample(&s))) return S_OK;   /* encodeur occupe : au prochain tour */
        last->GetBufferByIndex(0, &a); s->GetBufferByIndex(0, &b); a.As(&da); b.As(&db);
        da->GetResource(IID_PPV_ARGS(&ta)); db->GetResource(IID_PPV_ARGS(&tb)); da->GetSubresourceIndex(&ia); db->GetSubresourceIndex(&ib);
        R.ctx->CopySubresourceRegion(tb.Get(), ib, 0, 0, 0, ta.Get(), ia, 0);
        a->GetCurrentLength(&n); b->SetCurrentLength(n); last = s;
        return video(s.Get(), t);
    }
    HRESULT sound(const BYTE *p, UINT n) {   /* n echantillons ; p nul : silence */
        ComPtr<IMFMediaBuffer> b; ComPtr<IMFSample> s; BYTE *d; HRESULT hr;
        if (!OK(hr = MFCreateMemoryBuffer(n * 4, &b)) || !OK(hr = b->Lock(&d, 0, 0))) return hr;
        if (p) memcpy(d, p, n * 4); else memset(d, 0, n * 4);
        b->Unlock(); b->SetCurrentLength(n * 4);
        MFCreateSample(&s); s->AddBuffer(b.Get()); s->SetSampleTime(na * 10000000 / 48000); s->SetSampleDuration((LONGLONG)n * 10000000 / 48000); na += n;
        return sw->WriteSample(as, s.Get());
    }
    HRESULT silence_to(LONGLONG t) {   /* comble un trou pour garder le son cale sur l'image */
        LONGLONG miss = t * 48000 / 10000000 - na; HRESULT hr = S_OK;
        while (OK(hr) && miss > 0) { UINT n = (UINT)(miss > 4800 ? 4800 : miss); hr = sound(0, n); miss -= n; }
        return hr;
    }
};

static DWORD WINAPI rec_thread(void *) {
    CoInitializeEx(0, COINIT_MULTITHREADED);
    {
        Enc e; HRESULT hr = e.open(true); ComPtr<IAudioClient> cl; ComPtr<IAudioCaptureClient> cc;
        if (!OK(hr)) hr = e.open(false);   /* encodeur sans mode qualite : debit moyen */
        if (OK(hr) && e.audio) cc = audio_open(cl);
        LONGLONG seen = 0, img = -1; bool stall = false;   /* dernier tour ; derniere image du jeu */
        while (OK(hr)) {
            bool ending = R.stop != 0;
            WaitForSingleObject(R.ev, 10);
            for (;;) {
                Shared *s = 0; ComPtr<IMFSample> smp;
                EnterCriticalSection(&R.cs); if (R.sl[R.rd].full) s = &R.sl[R.rd];
                if (s) {   /* sous verrou : le jeu peut refaire les textures si la taille change */
                    if (OK(e.al->AllocateSample(&smp))) { hr = e.convert(*s, smp.Get()); LONGLONG t = s->t; if (img >= 0 && t - img > 1200000) stall = true; img = t; if (OK(hr)) { e.last = smp; hr = e.video(smp.Get(), t); } }
                    s->full = false; R.rd = (R.rd + 1) % NS;
                }
                LeaveCriticalSection(&R.cs);
                if (!s || !OK(hr)) break;
            }
            LONGLONG now = qpc100() - R.t0;
            /* apres un blocage du jeu, la capture par processus de Windows garde jusqu'a 150 ms de son en attente sans le dire dans ses horodatages : on repart d'une capture neuve (IAudioClient::Reset la rend muette) */
            if (now - seen > 1200000) stall = true;
            seen = now;
            if (stall && cc) { ComPtr<IAudioClient> c2; ComPtr<IAudioCaptureClient> n2 = audio_open(c2); if (n2) { cl->Stop(); cl = c2; cc = n2; } now = seen = qpc100() - R.t0; }
            stall = false;
            if (OK(hr) && e.last && now - e.tv > 5000000) hr = e.repeat(now);
            if (OK(hr) && e.audio) {
                UINT32 n; BYTE *p; DWORD fl; UINT64 pos, q;
                while (cc && OK(cc->GetNextPacketSize(&n)) && n && OK(cc->GetBuffer(&p, &n, &fl, &pos, &q))) {
                    LONGLONG t = (LONGLONG)q - R.t0;
                    if (t > now || t < now - 10000000) t = now - (LONGLONG)n * 10000000 / 48000;   /* horloge absente */
                    if (t * 48000 / 10000000 > e.na + 1440) hr = e.silence_to(t);
                    LONGLONG av = e.na - t * 48000 / 10000000; UINT sk = av > 1440 ? (UINT)(av < n ? av : n) : 0;   /* son arrive apres le silence mis a sa place : on saute ce qui est deja passe, sinon tout le reste est en retard */
                    if (OK(hr) && sk < n && t > -(LONGLONG)n * 10000000 / 48000) hr = e.sound(fl & AUDCLNT_BUFFERFLAGS_SILENT ? 0 : p + sk * 4, n - sk);
                    cc->ReleaseBuffer(n);
                    if (!OK(hr)) break;
                }
                if (OK(hr) && now - e.na * 10000000 / 48000 > 10000000) hr = e.silence_to(now - 5000000);
            }
            if (ending) break;
        }
        if (cl) cl->Stop();
        if (OK(hr) && e.sw) hr = e.flush();
        e.last.Reset(); e.pend.Reset();
        if (e.sw) { HRESULT h2 = e.sw->Finalize(); if (OK(hr)) hr = h2; }
        e.sw.Reset(); if (R.drop) DeleteFileW(R.file);
        if (!OK(hr)) R.err = hr;
        InterlockedExchange(&R.on, 0);
    }
    CoUninitialize();
    return 0;
}
static void rec_join(void) { if (R.th) { WaitForSingleObject(R.th, 10000); CloseHandle(R.th); R.th = 0; } }

extern "C" int rec_on(void) { return R.on && !R.stop; }
extern "C" long rec_error(void) { return InterlockedExchange(&R.err, 0); }
extern "C" void rec_stop(int keep) { if (R.on) { R.drop = !keep; InterlockedExchange(&R.stop, 1); } }   /* le fil finit le fichier tout seul, ou l'efface */
extern "C" int rec_start(const char *file, int fps) {   /* 1 si lance ; la 1re image arrive au prochain affichage */
    ComPtr<ID3D11Device> gd; int r[4]; UINT w, h;
    if (R.on || !g_sc || !g_last || !(rgba(g_ld.Format) || bgra(g_ld.Format)) || !mf_init()) return 0;
    rec_join();
    if (!R.ev) { InitializeCriticalSection(&R.cs); R.ev = CreateEventW(0, 0, 0, 0); }
    if (!OK(g_sc->GetDevice(IID_PPV_ARGS(&gd)))) return 0;
    for (int i = 0; i < NS; i++) R.sl[i] = Shared();
    if (!R.dev && !make_device(gd.Get(), R.dev, R.ctx, R.mgr)) { R.dev.Reset(); return 0; }
    img_rect(g_ld.Width, g_ld.Height, r); w = r[2] - r[0]; h = r[3] - r[1];
    if ((int)w < 64 || (int)h < 64) return 0;
    R.oh = h > 960 ? 960 : h & ~1u; R.ow = (UINT)((ULONGLONG)w * R.oh / h + 1) & ~1u;   /* 960 lignes au plus : au-dela le jeu n'a pas plus de detail */
    MultiByteToWideChar(CP_ACP, 0, file, -1, R.file, MAX_PATH);
    R.fps = fps; R.wr = R.rd = 0; R.stop = 0; R.err = 0; R.drop = 0; R.t0 = qpc100(); R.on = 1;
    if (!(R.th = CreateThread(0, 0, rec_thread, 0, 0, 0))) { R.on = 0; return 0; }
    return 1;
}
static void rec_frame(ID3D11Device *gd, ID3D11DeviceContext *gc, ID3D11Texture2D *bb) {
    int r[4]; UINT w, h; static LONGLONG tl; LONGLONG t = qpc100() - R.t0;
    if (!rec_on()) return;
    if (t > tl && t - tl < 10000000 / 75) return;   /* jamais plus de 60 images par seconde */
    img_rect(g_ld.Width, g_ld.Height, r); w = r[2] - r[0]; h = r[3] - r[1];
    if ((int)w < 64 || (int)h < 64 || !TryEnterCriticalSection(&R.cs)) return;   /* l'encodeur travaille : le jeu n'attend jamais */
    Shared &s = R.sl[R.wr];
    if (s.full) ;   /* encodeur en retard : cette image est sautee */
    else if ((s.w == w && s.h == h) || s.make(R.dev.Get(), gd, w, h, rgba(g_ld.Format) ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM)) {
        if (s.mg->AcquireSync(0, 0) == S_OK) {
            D3D11_BOX b = { (UINT)r[0], (UINT)r[1], 0, (UINT)r[2], (UINT)r[3], 1 };
            gc->CopySubresourceRegion(s.game.Get(), 0, 0, 0, 0, bb, 0, &b); s.mg->ReleaseSync(0);
            s.t = t; s.full = true; R.wr = (R.wr + 1) % NS; tl = t; SetEvent(R.ev);
        }
    }
    LeaveCriticalSection(&R.cs);
}

/* ---------- lecture dans l'image du jeu ---------- */
class Notify : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IMFMediaEngineNotify> {
public:
    volatile LONG ready = 0, err = 0, end = 0;
    STDMETHODIMP EventNotify(DWORD e, DWORD_PTR, DWORD) {
        if (e == MF_MEDIA_ENGINE_EVENT_LOADEDMETADATA) ready = 1; else if (e == MF_MEDIA_ENGINE_EVENT_ERROR) err = 1;
        else if (e == MF_MEDIA_ENGINE_EVENT_ENDED) end = 1; else if (e == MF_MEDIA_ENGINE_EVENT_SEEKED || e == MF_MEDIA_ENGINE_EVENT_PLAYING) end = 0;
        return S_OK;
    }
};
static struct Play {
    ComPtr<ID3D11Device> dev; ComPtr<ID3D11DeviceContext> ctx; ComPtr<IMFDXGIDeviceManager> mgr; ComPtr<IMFMediaEngine> en; ComPtr<Notify> cb;
    Shared s; float box[4]; bool has, started; double at;   /* box : cadre dans l'image du jeu, 0..1 */
} P;
extern "C" void play_close(void) { if (P.en) P.en->Shutdown(); P.en.Reset(); P.cb.Reset(); P.s = Shared(); P.has = false; }
extern "C" int play_open(const char *file, double at, float x0, float y0, float x1, float y1) {
    ComPtr<ID3D11Device> gd; ComPtr<IMFMediaEngineClassFactory> f; ComPtr<IMFAttributes> a; wchar_t w[MAX_PATH];
    play_close();
    if (!g_sc || !mf_init() || !OK(g_sc->GetDevice(IID_PPV_ARGS(&gd)))) return 0;
    CoInitializeEx(0, COINIT_APARTMENTTHREADED);
    if (!P.dev && !make_device(gd.Get(), P.dev, P.ctx, P.mgr)) { P.dev.Reset(); return 0; }
    if (!OK(CoCreateInstance(CLSID_MFMediaEngineClassFactory, 0, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return 0;
    P.cb = Make<Notify>(); MFCreateAttributes(&a, 3);
    a->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, P.cb.Get()); a->SetUnknown(MF_MEDIA_ENGINE_DXGI_MANAGER, P.mgr.Get());
    a->SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, DXGI_FORMAT_B8G8R8A8_UNORM);
    if (!OK(f->CreateInstance(0, a.Get(), &P.en))) return 0;
    MultiByteToWideChar(CP_ACP, 0, file, -1, w, MAX_PATH);
    BSTR u = SysAllocString(w); HRESULT hr = P.en->SetSource(u); SysFreeString(u);
    P.box[0] = x0; P.box[1] = y0; P.box[2] = x1; P.box[3] = y1; P.at = at; P.has = P.started = false;
    return OK(hr);
}
extern "C" int play_poll(void) {   /* a chaque image ; -1 erreur, 0 chargement, 1 lecture ou pause, 2 fini */
    if (!P.en || P.cb->err) return -1;
    if (!P.cb->ready) return 0;
    if (!P.started) { P.started = true; if (P.at > 0) P.en->SetCurrentTime(P.at); P.en->Play(); }
    return P.cb->end ? 2 : 1;
}
extern "C" void play_pause(int on) { if (P.en) { if (on) P.en->Pause(); else P.en->Play(); } }
extern "C" double play_time(void) { return P.en ? P.en->GetCurrentTime() : 0; }
extern "C" double play_length(void) { double d = P.en ? P.en->GetDuration() : 0; return d > 0 && d < 1e6 ? d : 0; }   /* fichier coupe : duree inconnue */
extern "C" void play_seek(double t) { if (P.en) { double d = play_length(); if (d && t > d - .1) t = d - .1; P.en->SetCurrentTime(t < 0 ? 0 : t); } }
extern "C" void play_rate(double r) { if (P.en) { P.en->SetDefaultPlaybackRate(r); P.en->SetPlaybackRate(r); } }
static bool play_frame(ID3D11Device *gd, ID3D11DeviceContext *gc, ID3D11Texture2D *bb) {   /* true si l'image du jeu a ete completee */
    int r[4]; DWORD vw, vh; LONGLONG pts; UINT w, h;
    if (!P.en || !P.cb->ready || !OK(P.en->GetNativeVideoSize(&vw, &vh)) || !vw || !vh) return false;
    img_rect(g_ld.Width, g_ld.Height, r);
    float bw = (r[2] - r[0]) * (P.box[2] - P.box[0]), bh = (r[3] - r[1]) * (P.box[3] - P.box[1]);
    if (bw * vh > bh * vw) { h = (UINT)bh; w = (UINT)(bh * vw / vh); } else { w = (UINT)bw; h = (UINT)(bw * vh / vw); }
    if (w < 16 || h < 16) return false;
    if ((P.s.w != w || P.s.h != h) && !P.s.make(P.dev.Get(), gd, w, h, rgba(g_ld.Format) ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM)) return false;
    if (P.en->OnVideoStreamTick(&pts) == S_OK && P.s.mo->AcquireSync(0, 5) == S_OK) {
        RECT d = { 0, 0, (LONG)w, (LONG)h }; MFARGB k = { 0, 0, 0, 255 };
        if (OK(P.en->TransferVideoFrame(P.s.ours.Get(), 0, &d, &k))) P.has = true;
        P.s.mo->ReleaseSync(0);
    }
    if (P.has && P.s.mg->AcquireSync(0, 5) == S_OK) {
        UINT x = r[0] + (UINT)((r[2] - r[0]) * P.box[0] + (bw - w) / 2), y = r[1] + (UINT)((r[3] - r[1]) * P.box[1] + (bh - h) / 2);
        gc->CopySubresourceRegion(bb, 0, x, y, 0, P.s.game.Get(), 0, 0); P.s.mg->ReleaseSync(0);
    }
    return true;
}

/* ---------- logo anime du titre (logo.bin, logo.hlsl), dessine net par-dessus l'image du jeu ---------- */
#include "logo_vs.h"
#include "logo_ps.h"
static struct Logo {
    ComPtr<ID3D11Device> dev; ComPtr<ID3D11DeviceContext> dc; ComPtr<ID3D11ShaderResourceView> tx; ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11SamplerState> sm; ComPtr<ID3D11BlendState> bl; ComPtr<ID3D11RasterizerState> rs; ComPtr<ID3D11Buffer> cb;
    bool bad; float x, y, s; DWORD seen, t0;
} L;
extern "C" int logo_show(float x, float y, float s) {   /* a rappeler a chaque image ; 0 = impossible sur ce PC */
    DWORD now = GetTickCount();
    if (!L.t0) L.t0 = now;   /* l'entree animee ne joue qu'une fois par lancement du jeu */
    L.x = x; L.y = y; L.s = s; L.seen = now;
    return g_sc && !L.bad;
}
static bool logo_init(ID3D11Device *gd) {
    HMODULE me; HRSRC r; D3D11_TEXTURE2D_DESC d = {}; D3D11_SUBRESOURCE_DATA sd[4]; ComPtr<ID3D11Texture2D> t; D3D11_BUFFER_DESC b = {}; int i;
    L.dev = gd; L.dc.Reset();
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&L, &me);
    if (!(r = FindResourceA(me, "LOGO", (LPCSTR)RT_RCDATA))) return false;
    const BYTE *p = (const BYTE *)LockResource(LoadResource(me, r)); if (!p) return false;
    d.Width = 736; d.Height = 216; d.MipLevels = 4; d.ArraySize = 1; d.Format = DXGI_FORMAT_R8_UNORM; d.SampleDesc.Count = 1; d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    for (i = 0; i < 4; i++) { sd[i].pSysMem = p; sd[i].SysMemPitch = 736 >> i; sd[i].SysMemSlicePitch = 0; p += (736 >> i) * (216 >> i); }
    CD3D11_SAMPLER_DESC s(D3D11_DEFAULT); s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; s.AddressU = s.AddressV = D3D11_TEXTURE_ADDRESS_BORDER; s.BorderColor[0] = 0;
    CD3D11_BLEND_DESC bd(D3D11_DEFAULT); D3D11_RENDER_TARGET_BLEND_DESC &q = bd.RenderTarget[0]; q.BlendEnable = TRUE; q.SrcBlend = q.SrcBlendAlpha = D3D11_BLEND_ONE; q.DestBlend = q.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    CD3D11_RASTERIZER_DESC rd(D3D11_DEFAULT); rd.CullMode = D3D11_CULL_NONE;
    b.ByteWidth = 32; b.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    return OK(gd->CreateTexture2D(&d, sd, &t)) && OK(gd->CreateShaderResourceView(t.Get(), 0, &L.tx)) && OK(gd->CreateVertexShader(logo_vs, sizeof logo_vs, 0, &L.vs))
        && OK(gd->CreatePixelShader(logo_ps, sizeof logo_ps, 0, &L.ps)) && OK(gd->CreateSamplerState(&s, &L.sm)) && OK(gd->CreateBlendState(&bd, &L.bl))
        && OK(gd->CreateRasterizerState(&rd, &L.rs)) && OK(gd->CreateBuffer(&b, 0, &L.cb)) && OK(gd->CreateDeferredContext(0, &L.dc));
}
static void logo_frame(ID3D11Device *gd, ID3D11DeviceContext *gc, ID3D11Texture2D *bb, const D3D11_TEXTURE2D_DESC &d) {
    DWORD now = GetTickCount(); int r[4]; ComPtr<ID3D11RenderTargetView> rt; ComPtr<ID3D11CommandList> cl;
    if (!L.seen || L.bad || now - L.seen > 160) return;
    if (L.dev.Get() != gd && !logo_init(gd)) { L.bad = true; return; }
    if (!OK(gd->CreateRenderTargetView(bb, 0, &rt))) { L.bad = true; return; }
    float t = (now - L.t0) / 1000.0f, e = t < 0.7f ? 1 - t / 0.7f : 0; e = e * e * e;   /* entree : glisse depuis la droite */
    float out = now - L.seen > 60 ? 1 - (now - L.seen - 60) / 100.0f : 1;
    float c[8] = { -5 / 92.0f, -6 / 27.0f, 102 / 92.0f, 39 / 27.0f, t, (1 - e) * out, 0, 0 };
    img_rect(d.Width, d.Height, r);
    float kx = (r[2] - r[0]) / 320.0f, ky = (r[3] - r[1]) / 240.0f;
    D3D11_VIEWPORT vp = { r[0] + (L.x - 5 * L.s + e * 14) * kx, r[1] + (L.y - 6 * L.s) * ky, 102 * L.s * kx, 39 * L.s * ky, 0, 1 };   /* marge autour : la vague et le halo ne sont pas coupes */
    ID3D11DeviceContext *x = L.dc.Get();   /* contexte a part : les reglages de dessin du jeu ne bougent pas */
    x->UpdateSubresource(L.cb.Get(), 0, 0, c, 0, 0);
    x->OMSetRenderTargets(1, rt.GetAddressOf(), 0); x->OMSetBlendState(L.bl.Get(), 0, ~0u); x->RSSetState(L.rs.Get()); x->RSSetViewports(1, &vp);
    x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP); x->VSSetShader(L.vs.Get(), 0, 0); x->PSSetShader(L.ps.Get(), 0, 0);
    x->VSSetConstantBuffers(0, 1, L.cb.GetAddressOf()); x->PSSetConstantBuffers(0, 1, L.cb.GetAddressOf());
    x->PSSetShaderResources(0, 1, L.tx.GetAddressOf()); x->PSSetSamplers(0, 1, L.sm.GetAddressOf()); x->Draw(4, 0);
    if (OK(x->FinishCommandList(FALSE, &cl))) gc->ExecuteCommandList(cl.Get(), TRUE); else L.bad = true;
}

/* ---------- Present ---------- */
static HRESULT STDMETHODCALLTYPE hk_present(IDXGISwapChain *sc, UINT sync, UINT flags) {
    DXGI_SWAP_CHAIN_DESC sd; ComPtr<ID3D11Device> gd; ComPtr<ID3D11DeviceContext> gc; ComPtr<ID3D11Texture2D> bb; D3D11_TEXTURE2D_DESC d; DWORD pid = 0;
    if (!(flags & DXGI_PRESENT_TEST) && OK(sc->GetDesc(&sd)) && GetWindowThreadProcessId(sd.OutputWindow, &pid) && pid == GetCurrentProcessId()
        && OK(sc->GetDevice(IID_PPV_ARGS(&gd))) && OK(sc->GetBuffer(0, IID_PPV_ARGS(&bb)))) {
        gd->GetImmediateContext(&gc); bb->GetDesc(&d); g_sc = sc;
        if (d.SampleDesc.Count == 1) {
            if (!g_last || g_ld.Width != d.Width || g_ld.Height != d.Height || g_ld.Format != d.Format) {
                D3D11_TEXTURE2D_DESC c = d; c.BindFlags = 0; c.MiscFlags = 0; c.CPUAccessFlags = 0; c.Usage = D3D11_USAGE_DEFAULT;
                g_last.Reset(); gd->CreateTexture2D(&c, 0, &g_last); g_ld = d;
            }
            play_frame(gd.Get(), gc.Get(), bb.Get());
            if (g_last) gc->CopyResource(g_last.Get(), bb.Get());
            rec_frame(gd.Get(), gc.Get(), bb.Get());
            logo_frame(gd.Get(), gc.Get(), bb.Get(), d);   /* apres la copie : jamais dans une video */
        }
    }
    return o_present(sc, sync, flags);
}
extern "C" int gfx_init(void) {   /* une chaine d'images d'essai donne l'adresse de Present, commune a tout le processus ; 0 si D3D11 absent */
    WNDCLASSA wc = {}; DXGI_SWAP_CHAIN_DESC d = {}; ComPtr<IDXGISwapChain> sc; ComPtr<ID3D11Device> dev; HWND w; HRESULT hr; DWORD old;
    wc.lpfnWndProc = DefWindowProcA; wc.hInstance = GetModuleHandleA(0); wc.lpszClassName = "re3gfx"; RegisterClassA(&wc);
    if (!(w = CreateWindowA("re3gfx", "", WS_POPUP, 0, 0, 16, 16, 0, 0, wc.hInstance, 0))) return 0;   /* jamais montree, detruite aussitot */
    d.BufferCount = 1; d.BufferDesc.Width = d.BufferDesc.Height = 16; d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.OutputWindow = w; d.SampleDesc.Count = 1; d.Windowed = TRUE;
    hr = D3D11CreateDeviceAndSwapChain(0, D3D_DRIVER_TYPE_HARDWARE, 0, 0, 0, 0, D3D11_SDK_VERSION, &d, &sc, &dev, 0, 0);
    if (OK(hr)) {
        void **vt = *(void ***)sc.Get(); o_present = (PresentFn)vt[8];
        if (VirtualProtect(&vt[8], sizeof(void *), PAGE_READWRITE, &old)) { vt[8] = (void *)hk_present; VirtualProtect(&vt[8], sizeof(void *), old, &old); }
        else hr = E_FAIL;
    }
    sc.Reset(); dev.Reset(); DestroyWindow(w);
    return OK(hr);
}
extern "C" int gfx_grab(void **bits, int *w, int *h) {   /* derniere image du jeu, 32 bits BGRA ; a liberer avec free */
    ComPtr<ID3D11Device> gd; ComPtr<ID3D11DeviceContext> gc; ComPtr<ID3D11Texture2D> st; D3D11_TEXTURE2D_DESC c = g_ld; D3D11_MAPPED_SUBRESOURCE m;
    if (!g_sc || !g_last || !(rgba(g_ld.Format) || bgra(g_ld.Format)) || !OK(g_sc->GetDevice(IID_PPV_ARGS(&gd)))) return 0;
    c.BindFlags = c.MiscFlags = 0; c.Usage = D3D11_USAGE_STAGING; c.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (!OK(gd->CreateTexture2D(&c, 0, &st))) return 0;
    gd->GetImmediateContext(&gc); gc->CopyResource(st.Get(), g_last.Get());
    unsigned *o = (unsigned *)malloc(c.Width * c.Height * 4); if (!o || !OK(gc->Map(st.Get(), 0, D3D11_MAP_READ, 0, &m))) { free(o); return 0; }
    for (UINT y = 0; y < c.Height; y++) {
        const unsigned *s = (const unsigned *)((BYTE *)m.pData + y * m.RowPitch); unsigned *q = o + y * c.Width;
        if (rgba(c.Format)) for (UINT x = 0; x < c.Width; x++) q[x] = (s[x] & 0xFF00FF00) | (s[x] >> 16 & 255) | (s[x] & 255) << 16;
        else memcpy(q, s, c.Width * 4);
    }
    gc->Unmap(st.Get(), 0); *bits = o; *w = c.Width; *h = c.Height; return 1;
}
extern "C" int gfx_put(const void *bits, int w, int h) {   /* affiche une image complete a la place du jeu (jeu en pause) */
    ComPtr<ID3D11Device> gd; ComPtr<ID3D11DeviceContext> gc; ComPtr<ID3D11Texture2D> bb; D3D11_TEXTURE2D_DESC d; std::vector<unsigned> t;
    if (!g_sc || !OK(g_sc->GetDevice(IID_PPV_ARGS(&gd))) || !OK(g_sc->GetBuffer(0, IID_PPV_ARGS(&bb)))) return 0;
    bb->GetDesc(&d); if ((int)d.Width != w || (int)d.Height != h) return 0;
    t.assign((const unsigned *)bits, (const unsigned *)bits + w * h);
    for (unsigned &c : t) c = rgba(d.Format) ? 0xFF000000 | (c & 0xFF00) | (c >> 16 & 255) | (c & 255) << 16 : 0xFF000000 | c;
    gd->GetImmediateContext(&gc); gc->UpdateSubresource(bb.Get(), 0, 0, t.data(), w * 4, 0);
    return OK(hk_present(g_sc, 1, 0));
}
