#include <windows.h>
#include <mmsystem.h>
#include <math.h>
#include <time.h>
#include "hxcmod.h"
#include "resource.h"

// Application Constants
#define W 400
#define H 240
#define MAX_STARS 80

// === Lookup Tables (LUT) for Performance ===
#define SIN_SIZE 1024
static int sinLUT[SIN_SIZE];          // Precomputed sine values to avoid slow sin() calls in rendering
static int distTable[W * H];          // Distance-from-origin table for plasma effects

typedef struct { float x, y, z; } Star;

// Software Rendering Buffers
static unsigned int buffer[W * H];    // 32-bit pixel buffer (ARGB)
static BITMAPINFO bmi;                // Header for SetDIBitsToDevice
static Star stars[MAX_STARS];

// === Cached GDI Objects ===
// We create these once at startup and reuse them to prevent resource leaks and GDI churn
static HFONT gFontTitle, gFontHeader, gFontText;
static HPEN gPenGlow[3], gPenNeon[2], gPenClose, gPenSep, gPenBtn;
static HDC gMemDC;
static HBITMAP gMemBmp, gOldBmp;

// Global State
int t = 0;                            // Master animation tick
int scroll = 0;                       // Scroller position
int isGenerating = 0;                 // Serial generation state
int genTicks = 0;                     // Counter for generation progress

// Text Buffers
char scroller[] = "     >>> COMPACT VERSION - GREETZ TO ALL REVERSE ENGINEERS - CODING SECRETS UNVEILED - STAY LEGAL :) <<<     ";
int copyTicks = 0;                    // Timer for "DONE!" feedback on copy button
int isPressedGen = 0, isPressedCopy = 0; // Button tactile states
char serialField[64] = "KEY: XXXX-XXXX-XXXX-XXXX-XXXX";

// === Audio Management ===
modcontext modctx;                    // HxCModPlayer context
HWAVEOUT hWaveOut;                    // Windows WaveOut handle
WAVEHDR waveHdr[2];                   // Double buffering for audio
short audioBuffer[2][8192];           // Audio sample buffers (4096 samples * 2 channels)
HANDLE hAudioThread;
BOOL bAudioRunning = FALSE;

// High-priority audio thread to ensure stutter-free music playback
DWORD WINAPI AudioThread(LPVOID lpParam) {
    int curBuf = 0;
    while (bAudioRunning) {
        // Only fill and play the buffer if Windows has finished playing it
        if (waveHdr[curBuf].dwFlags & WHDR_DONE) {
            hxcmod_fillbuffer(&modctx, (msample*)audioBuffer[curBuf], 4096, NULL);
            waveOutWrite(hWaveOut, &waveHdr[curBuf], sizeof(WAVEHDR));
            curBuf = (curBuf + 1) % 2;
        }
        Sleep(10); // Sleep to yield CPU time
    }
    return 0;
}

// Loads the MOD music from embedded resources and starts the playback
void initAudio(HWND hwnd) {
    // 1. Find and load the MOD file from resources
    HRSRC hRes = FindResource(NULL, MAKEINTRESOURCE(IDR_MOD_MUSIC), RT_RCDATA);
    if (!hRes) return;
    HGLOBAL hData = LoadResource(NULL, hRes);
    if (!hData) return;
    void* pData = LockResource(hData);
    DWORD size = SizeofResource(NULL, hRes);

    // 2. Initialize HxCModPlayer
    if (!hxcmod_init(&modctx)) return;
    hxcmod_setcfg(&modctx, 44100, 1, 1);
    if (!hxcmod_load(&modctx, pData, size)) return;

    // 3. Open Windows Wave Device (44.1kHz, 16-bit, Stereo)
    WAVEFORMATEX wfx = {WAVE_FORMAT_PCM, 2, 44100, 44100 * 4, 4, 16, 0};
    if (waveOutOpen(&hWaveOut, WAVE_MAPPER, &wfx, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) return;

    // 4. Prepare and prime the double-buffers
    for (int i = 0; i < 2; i++) {
        waveHdr[i].lpData = (LPSTR)audioBuffer[i];
        waveHdr[i].dwBufferLength = 8192 * sizeof(short);
        waveHdr[i].dwFlags = 0;
        waveOutPrepareHeader(hWaveOut, &waveHdr[i], sizeof(WAVEHDR));
        hxcmod_fillbuffer(&modctx, (msample*)audioBuffer[i], 4096, NULL);
        waveOutWrite(hWaveOut, &waveHdr[i], sizeof(WAVEHDR));
    }

    // 5. Fire up the audio thread
    bAudioRunning = TRUE;
    hAudioThread = CreateThread(NULL, 0, AudioThread, NULL, 0, NULL);
}

void cleanupAudio() {
    bAudioRunning = FALSE;
    WaitForSingleObject(hAudioThread, 1000);
    waveOutReset(hWaveOut);
    for (int i = 0; i < 2; i++) waveOutUnprepareHeader(hWaveOut, &waveHdr[i], sizeof(WAVEHDR));
    waveOutClose(hWaveOut);
    hxcmod_unload(&modctx);
}

// Precomputes sine and distance tables for fast rendering
void initLUT() {
    for (int i = 0; i < SIN_SIZE; i++)
        sinLUT[i] = (int)(sin(i * 2.0 * M_PI / SIN_SIZE) * 256);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            distTable[y * W + x] = (int)sqrt((double)(x * x + y * y));
}

static inline int fastSin(int idx) {
    return sinLUT[idx & (SIN_SIZE - 1)];
}

void initStars() {
    for (int i = 0; i < MAX_STARS; i++) {
        stars[i].x = (float)(rand() % W - W / 2);
        stars[i].y = (float)(rand() % H - H / 2);
        stars[i].z = (float)(rand() % 1000 + 1);
    }
}

// Pre-creates all GDI objects to avoid allocation on every frame
void initGDI(HDC hdc) {
    gFontTitle = CreateFont(13, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, FIXED_PITCH, "Consolas");
    gFontHeader = CreateFont(18, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, FIXED_PITCH, "Courier New");
    gFontText = CreateFont(16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, FIXED_PITCH, "Consolas");

    gPenGlow[0] = CreatePen(PS_SOLID, 1, RGB(0, 80, 120));
    gPenGlow[1] = CreatePen(PS_SOLID, 1, RGB(0, 120, 180));
    gPenGlow[2] = CreatePen(PS_SOLID, 1, RGB(0, 60, 90));
    gPenNeon[0] = CreatePen(PS_SOLID, 1, RGB(0, 60, 80));
    gPenNeon[1] = CreatePen(PS_SOLID, 1, RGB(0, 200, 220));
    gPenClose   = CreatePen(PS_SOLID, 1, RGB(140, 160, 200));
    gPenSep     = CreatePen(PS_SOLID, 1, RGB(0, 100, 120));
    gPenBtn     = CreatePen(PS_SOLID, 1, RGB(80, 120, 180));

    // Create memory DC for double-buffering
    gMemDC = CreateCompatibleDC(hdc);
    gMemBmp = CreateCompatibleBitmap(hdc, W, H);
    gOldBmp = (HBITMAP)SelectObject(gMemDC, gMemBmp);
}

void cleanupGDI() {
    SelectObject(gMemDC, gOldBmp);
    DeleteDC(gMemDC);
    DeleteObject(gMemBmp);
    DeleteObject(gFontTitle);
    DeleteObject(gFontHeader);
    DeleteObject(gFontText);
    for (int i = 0; i < 3; i++) DeleteObject(gPenGlow[i]);
    for (int i = 0; i < 2; i++) DeleteObject(gPenNeon[i]);
    DeleteObject(gPenClose);
    DeleteObject(gPenSep);
    DeleteObject(gPenBtn);
}

// Utility to draw colorful gradients directly into the 32-bit pixel buffer
void drawGradientToBuffer(int bx, int by, int bw, int bh, COLORREF c1, COLORREF c2) {
    int r1 = GetRValue(c1), g1 = GetGValue(c1), b1 = GetBValue(c1);
    int dr = GetRValue(c2) - r1, dg = GetGValue(c2) - g1, db = GetBValue(c2) - b1;
    for (int i = 0; i < bh; i++) {
        int r = r1 + dr * i / bh;
        int g = g1 + dg * i / bh;
        int b = b1 + db * i / bh;
        unsigned int color = (r << 16) | (g << 8) | b;
        int py = by + i;
        if (py < 0 || py >= H) continue;
        unsigned int *row = &buffer[py * W];
        int endx = bx + bw;
        if (endx > W) endx = W;
        for (int px = (bx < 0 ? 0 : bx); px < endx; px++)
            row[px] = color;
    }
}

// Win32 Clipboard Helper
void setClipboard(const char* text) {
    if (!OpenClipboard(NULL)) return;
    EmptyClipboard();
    int len = lstrlen(text);
    HGLOBAL hGlob = GlobalAlloc(GMEM_MOVEABLE, len + 1);
    if (hGlob) {
        LPSTR p = (LPSTR)GlobalLock(hGlob);
        if (p) {
            lstrcpy(p, text);
            GlobalUnlock(hGlob);
            SetClipboardData(CF_TEXT, hGlob);
        }
    }
    CloseClipboard();
}

// === MAIN RENDERING LOOP (Software Rendering) ===
// This handles the background effects (plasma, stars) and gradient-based UI elements
void render() {
    int tt = t * 3;

    // 1. PLASMA EFFECT: Calculated per-pixel using additive sines
    for (int y = 0; y < H; y++) {
        unsigned int *row = &buffer[y * W];
        int *distRow = &distTable[y * W];
        int sinY = fastSin(y * 3 + tt);
        int darkLine = y & 1; // Used for "Scanlines" effect
        for (int x = 0; x < W; x++) {
            // Combine multiple sine waves for chaotic movement
            int v = fastSin(x * 3 + tt) + sinY +
                    fastSin((x + y) * 2 + tt) +
                    fastSin(distRow[x] * 2 + tt);

            int r = (128 + (fastSin(v) >> 2)) >> 2;
            int g = (128 + (fastSin(v + 341) >> 2)) >> 2;
            int b = (128 + (fastSin(v + 682) >> 2)) >> 2;

            // Clamp and convert to 32-bit color
            if (r < 0) r = 0; else if (r > 255) r = 255;
            if (g < 0) g = 0; else if (g > 255) g = 255;
            if (b < 0) b = 0; else if (b > 255) b = 255;

            unsigned int color = (r << 16) | (g << 8) | b;
            // Darken every second line to simulate CRT scanlines
            if (darkLine) color = (color >> 1) & 0x7F7F7F;
            row[x] = color;
        }
    }

    // 2. STARFIELD EFFECT: Simple 3D projection
    for (int i = 0; i < MAX_STARS; i++) {
        stars[i].z -= 6;
        if (stars[i].z <= 1) { // Reset star if it passes the viewer
            stars[i].z = 1000;
            stars[i].x = (float)(rand() % W - W / 2);
            stars[i].y = (float)(rand() % H - H / 2);
        }
        int sx = (int)(stars[i].x * 150 / stars[i].z + W / 2);
        int sy = (int)(stars[i].y * 150 / stars[i].z + H / 2);
        if (sx >= 0 && sx < W && sy >= 0 && sy < H) {
            // Brightness depends on distance (Z)
            int br = (int)(200 * (1000 - stars[i].z) / 1000);
            buffer[sy * W + sx] = (br << 16) | (br << 8) | br;
        }
    }

    // 3. UI GRADIENTS: Draw standard UI surfaces directly into pixels
    drawGradientToBuffer(4, 4, W - 8, 10, RGB(30, 60, 120), RGB(60, 120, 200));  // Title bar top
    drawGradientToBuffer(4, 14, W - 8, 10, RGB(50, 100, 180), RGB(20, 40, 80)); // Title bar bottom
    
    // Generate button background state (Red when waiting, Blue normally)
    if (isGenerating) {
        drawGradientToBuffer(131, 146, 138, 16, RGB(120, 20, 20), RGB(180, 40, 40));
        drawGradientToBuffer(131, 162, 138, 17, RGB(160, 30, 30), RGB(80, 10, 10));
    } else {
        drawGradientToBuffer(131, 146, 138, 16, RGB(40, 60, 100), RGB(60, 100, 160));
        drawGradientToBuffer(131, 162, 138, 17, RGB(50, 80, 140), RGB(30, 45, 70));
    }

    // 4. ANIMATION LOGIC
    if (copyTicks > 0) copyTicks--;
    t++;
    scroll += 2;
    if (isGenerating) {
        genTicks++;
        if (genTicks > 50) { // After 50 frames, "generation" is complete
            isGenerating = 0;
            genTicks = 0;
            wsprintf(serialField, "KEY: %04X-%04X-%04X-%04X-%04X", rand() % 65535, rand() % 65535, rand() % 65535, rand() % 65535, rand() % 65535);
        }
    }

    // 5. GLASS EFFECT (Glassmorphism)
    // Darken a specific area to create a semi-transparent "edit field" look
    for (int gy = 85; gy < 111; gy++) {
        unsigned int *row = &buffer[gy * W];
        for (int gx = 80; gx < 310; gx++) {
            unsigned int c = row[gx];
            row[gx] = ((c & 0xFEFEFE) >> 1); // Fast 50% darken using bitwise shift
        }
    }
}

// === UI VECTOR DRAWING ===
// Handles text rendering and vector borders (GDI objects)
void drawUI(HDC hdc) {
    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, GetStockObject(NULL_BRUSH));

    // 1. Window Outer Glow
    int glowOff[] = {0, 1, 2};
    int glowRad[] = {16, 14, 12};
    for (int i = 0; i < 3; i++) {
        SelectObject(hdc, gPenGlow[i]);
        RoundRect(hdc, glowOff[i], glowOff[i], W - glowOff[i], H - glowOff[i], glowRad[i], glowRad[i]);
    }

    // 2. Title Text with Shadow
    SelectObject(hdc, gFontTitle);
    SetTextColor(hdc, RGB(0, 0, 40));
    TextOut(hdc, 9, 6, "KEYGEN ART PROJECT v1.0", 23); // Shadow
    SetTextColor(hdc, RGB(220, 235, 255));
    TextOut(hdc, 8, 5, "KEYGEN ART PROJECT v1.0", 23); // Foreground

    // 3. Minimize [_] and Close [X] Buttons
    SelectObject(hdc, gPenClose);
    RoundRect(hdc, W - 42, 5, W - 26, 19, 6, 6);
    SetTextColor(hdc, RGB(200, 220, 255));
    RECT minRect = {W - 42, 2, W - 26, 16};
    DrawText(hdc, "_", 1, &minRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    
    RoundRect(hdc, W - 22, 5, W - 6, 19, 6, 6);
    SetTextColor(hdc, RGB(255, 100, 100));
    RECT closeRect = {W - 22, 5, W - 6, 19};
    DrawText(hdc, "X", 1, &closeRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    // 4. Inner Neon Border
    int nOff[][2] = {{7, 28}, {8, 29}};
    int nEnd[][2] = {{W-7, H-9}, {W-8, H-10}};
    for (int i = 0; i < 2; i++) {
        SelectObject(hdc, gPenNeon[i]);
        RoundRect(hdc, nOff[i][0], nOff[i][1], nEnd[i][0], nEnd[i][1], 10, 10);
    }

    // 5. Header Section
    SelectObject(hdc, gFontHeader);
    SetTextColor(hdc, RGB(0, 40, 0));
    TextOut(hdc, 121, 38, "[ KEYGEN ART ]", 14);
    SetTextColor(hdc, RGB(0, 255, 80));
    TextOut(hdc, 120, 37, "[ KEYGEN ART ]", 14);

    SelectObject(hdc, gPenSep);
    MoveToEx(hdc, 20, 58, NULL); LineTo(hdc, W - 20, 58);

    // 6. KEY Field Display
    SelectObject(hdc, gFontText);
    SetTextColor(hdc, RGB(120, 140, 180));
    TextOut(hdc, 30, 90, "KEY:", 4);
    
    // Unified Frame for Input Box and Copy Button
    SelectObject(hdc, gPenNeon[0]);
    RoundRect(hdc, 80, 85, 380, 111, 6, 6);
    MoveToEx(hdc, 310, 85, NULL); LineTo(hdc, 310, 111); // Internal separator line

    // Dynamic Color for Serial (Red when generating)
    if (isGenerating && (t % 10 < 5)) SetTextColor(hdc, RGB(255, 60, 60));
    else SetTextColor(hdc, RGB(0, 255, 255));
    TextOut(hdc, 87, 90, serialField + 5, lstrlen(serialField) - 5);

    // 7. COPY Button Logic & tactile effect
    RECT copyBtnRect = {310, 85, 380, 111};
    if (isPressedCopy) { copyBtnRect.top += 1; copyBtnRect.bottom += 1; copyBtnRect.left += 1; copyBtnRect.right += 1; }
    
    if (copyTicks > 0) { // Confirmation feedback
        HBRUSH yellowGlow = CreateSolidBrush(RGB(200, 200, 50));
        FillRect(hdc, &copyBtnRect, yellowGlow);
        DeleteObject(yellowGlow);
        SetTextColor(hdc, RGB(0, 0, 0));
    } else {
        SetTextColor(hdc, RGB(220, 240, 255));
    }
    DrawText(hdc, (copyTicks > 0) ? "DONE!" : "COPY", -1, &copyBtnRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    // 8. GENERATE Button
    RECT genBtnRect = {125, 140, 275, 180};
    if (isPressedGen) { genBtnRect.top += 2; genBtnRect.bottom += 2; genBtnRect.left += 1; genBtnRect.right += 1; }
    
    SelectObject(hdc, gPenBtn);
    SetTextColor(hdc, RGB(220, 240, 255));
    RoundRect(hdc, genBtnRect.left, genBtnRect.top, genBtnRect.right, genBtnRect.bottom, 10, 10);
    DrawText(hdc, isGenerating ? "WAIT..." : "GENERATE", -1, &genBtnRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    // 9. Bottom Scroller Section
    SelectObject(hdc, gPenSep);
    MoveToEx(hdc, 20, H - 35, NULL); LineTo(hdc, W - 20, H - 35);

    SetTextColor(hdc, RGB(255, 220, 0));
    int len = lstrlen(scroller);
    int textWidth = len * 10;
    int totalScroll = W + textWidth;
    int scrollerX = W - (scroll % totalScroll);
    TextOut(hdc, scrollerX, H - 31, scroller, len);
}

// === WIN32 MESSAGE HANDLER ===
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            srand((unsigned int)time(NULL));
            initLUT();
            initStars();
            // Create rounded region for transparent-like corners
            HRGN rgn = CreateRoundRectRgn(0, 0, W + 1, H + 1, 16, 16);
            SetWindowRgn(hwnd, rgn, TRUE);
            HDC hdc = GetDC(hwnd);
            initGDI(hdc);
            ReleaseDC(hwnd, hdc);
            initAudio(hwnd);
            // WS_EX_LAYERED allows overall window transparency
            SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);
            wsprintf(serialField, "KEY: %04X-%04X-%04X-%04X-%04X", rand() % 65535, rand() % 65535, rand() % 65535, rand() % 65535, rand() % 65535);
            return 0;
        }

        case WM_ACTIVATE: {
            // Fade-out when user clicks away from the window
            if (LOWORD(wParam) == WA_INACTIVE) {
                SetLayeredWindowAttributes(hwnd, 0, 180, LWA_ALPHA);
            } else {
                SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);
            }
            return 0;
        }

        case WM_LBUTTONDOWN: {
            int x = LOWORD(lParam);
            int y = HIWORD(lParam);
            // Title bar buttons hit-tests
            if (x >= W - 22 && x <= W - 6 && y >= 5 && y <= 19) { PostQuitMessage(0); return 0; }
            if (x >= W - 42 && x <= W - 26 && y >= 5 && y <= 19) { ShowWindow(hwnd, SW_MINIMIZE); return 0; }
            // Drag window from custom title bar
            if (y < 24) { SendMessage(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0); return 0; }
            
            // Generate button hit-test
            if (x >= 125 && x <= 275 && y >= 140 && y <= 180) {
                isPressedGen = 1;
                SetCapture(hwnd);
            }
            // Copy button hit-test
            if (x >= 310 && x <= 380 && y >= 85 && y <= 111) {
                isPressedCopy = 1;
                SetCapture(hwnd);
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            int x = LOWORD(lParam);
            int y = HIWORD(lParam);
            if (isPressedGen) {
                if (x >= 125 && x <= 275 && y >= 140 && y <= 180) {
                    isGenerating = 1;
                    genTicks = 0;
                }
                isPressedGen = 0;
                ReleaseCapture();
            }
            if (isPressedCopy) {
                if (x >= 310 && x <= 380 && y >= 85 && y <= 111) {
                    setClipboard(serialField + 5);
                    copyTicks = 20; // Feedback timer
                }
                isPressedCopy = 0;
                ReleaseCapture();
            }
            return 0;
        }

        case WM_ERASEBKGND: return 1; // Prevent flicker

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            // 1. Blit software pixel buffer to GDI memory DC
            SetDIBitsToDevice(gMemDC, 0, 0, W, H, 0, 0, 0, H, buffer, &bmi, DIB_RGB_COLORS);
            // 2. Draw Vector UI on top
            drawUI(gMemDC);
            // 3. Final single blit to screen (Double Buffering)
            BitBlt(hdc, 0, 0, W, H, gMemDC, 0, 0, SRCCOPY);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_DESTROY:
            cleanupAudio();
            cleanupGDI();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProc(hwnd, msg, wParam, lParam);
}

// === MAIN ENTRY POINT ===
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmd, int nShow) {
    (void)hPrev; (void)lpCmd;
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = W;
    bmi.bmiHeader.biHeight = -H; // Negative means top-down bitmap
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;

    WNDCLASS wc = {0};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hIcon = LoadIcon(hInst, MAKEINTRESOURCE(IDI_APP_ICON));
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = "kg";
    RegisterClass(&wc);

    HWND hwnd = CreateWindowEx(WS_EX_TOPMOST | WS_EX_LAYERED, "kg", NULL,
        WS_POPUP | WS_VISIBLE,
        (GetSystemMetrics(SM_CXSCREEN) - W) / 2,        (GetSystemMetrics(SM_CYSCREEN) - H) / 2,
        W, H, NULL, NULL, hInst, NULL);

    ShowWindow(hwnd, nShow);
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);

    // CRITICAL: Request 1ms resolution from Windows scheduler for smooth animation
    timeBeginPeriod(1);

    LARGE_INTEGER freq, lastTime, now;
    QueryPerformanceCounter(&lastTime);
    QueryPerformanceFrequency(&freq);
    double interval = (double)freq.QuadPart / 30.0;  // Aim for 30 FPS

    MSG msg;
    for (;;) {
        // 1. Process all pending Windows messages
        while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) goto done;
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }

        // 2. High-precision frame pacing
        QueryPerformanceCounter(&now);
        if ((double)(now.QuadPart - lastTime.QuadPart) >= interval) {
            lastTime = now;
            render();                    // Update pixels
            InvalidateRect(hwnd, NULL, FALSE); // Request WM_PAINT
            UpdateWindow(hwnd);           // Force immediate paint
        } else {
            Sleep(1); // Relieve CPU pressure
        }
    }
done:
    timeEndPeriod(1);
    return (int)msg.wParam;
}