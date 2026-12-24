/* A small Windows program of our own, for tests without any part of the game: GitHub compiles it, lifts it as it would the game, and plays it on every target.
   It does what the game does: a DLL beside it, Unicode windows, a picture of 32-bit colours put in a window, a sound buffer that goes round, keys, files and floating point. */
#define UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>

enum { WIDTH = 640, HEIGHT = 480, BOX = 32, RATE = 22050, SAMPLES = RATE, STILL = 220 };          /* the rings stand still after so many pictures */
__declspec(dllimport) void add_light(unsigned *pixels, unsigned count, unsigned light);
__declspec(dllimport) int attached(void);
static short g_sound[SAMPLES * 2];
static unsigned g_presses;

void *memset(void *to, int value, size_t n) { for (unsigned char *p = to; n--;) *p++ = (unsigned char)value; return to; }

static LRESULT CALLBACK on_message(HWND window, UINT message, WPARAM w, LPARAM l)
{
    if (message == WM_KEYDOWN) g_presses++;
    return DefWindowProcW(window, message, w, l);
}

static void fail(UINT step) { ExitProcess(100 + step); }

/* A file of the player's that is written, read back and must be the same. */
static int files_work(void)
{
    char text[8] = "stand-in", back[8] = { 0 };
    DWORD n;
    HANDLE f = CreateFileW(L"saved.dat", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE || !WriteFile(f, text, 8, &n, NULL)) return 0;
    CloseHandle(f);
    f = CreateFileW(L"saved.dat", GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE || !ReadFile(f, back, 8, &n, NULL)) return 0;
    CloseHandle(f);
    for (int i = 0; i < 8; i++) if (back[i] != text[i]) return 0;
    return 1;
}

static void sounds(HWAVEOUT *out, WAVEHDR *header)
{
    WAVEFORMATEX format = { WAVE_FORMAT_PCM, 2, RATE, RATE * 4, 4, 16, 0 };
    double a = 0, b = 1;                             /* a sine and a cosine, turned a little further for every sample */
    for (int i = 0; i < SAMPLES; i++) {
        const double turn = 0.1253 + i * 0.000002, next = a + b * turn;
        b -= next * turn, a = next;
        g_sound[2 * i] = (short)(a * 6000), g_sound[2 * i + 1] = (short)(b * 6000);
    }
    header->lpData = (char *)g_sound, header->dwBufferLength = sizeof g_sound, header->dwFlags = WHDR_BEGINLOOP | WHDR_ENDLOOP, header->dwLoops = 0xFFFFFFFF;
    if (waveOutOpen(out, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL)) return;      /* no sound card, as in the container of tests/test_wine.py */
    if (waveOutPrepareHeader(*out, header, sizeof *header) || waveOutWrite(*out, header, sizeof *header)) fail(2);
}

static void draw(unsigned *to, int x, int y, unsigned frame)
{
    for (int row = 0; row < HEIGHT; row++)
        for (int column = 0; column < WIDTH; column++) {
            const int inside = column >= x && column < x + BOX && row >= y && row < y + BOX;
            const float dx = (float)(column - 320), dy = (float)(row - 240);
            const unsigned ring = (unsigned)((dx * dx + dy * dy) * 0.004f) + frame;
            *to++ = inside ? 0xFFFF40u : row < 8 && (unsigned)column < g_presses * 10 ? 0xFF0000u : (ring & 0xFF) << 16 | (ring * 3 & 0xFF) << 8 | (255 - (ring & 0xFF));
        }
}

void start(void)
{
    const HINSTANCE self = GetModuleHandleW(NULL);
    WNDCLASSEXW class = { .cbSize = sizeof class };
    BITMAPINFO info = { .bmiHeader = { .biSize = sizeof info.bmiHeader, .biWidth = WIDTH, .biHeight = -HEIGHT, .biPlanes = 1, .biBitCount = 32 } };
    HWAVEOUT out;
    WAVEHDR header = { 0 };
    void *pixels;
    int x = 100, y = 100;

    class.lpfnWndProc = on_message, class.hInstance = self, class.lpszClassName = L"stand-in";
    if (!RegisterClassExW(&class) || !attached()) fail(3);
    const HWND window = CreateWindowExW(0, L"stand-in", L"Stand-in", WS_POPUP | WS_VISIBLE, 0, 0, WIDTH, HEIGHT, NULL, NULL, self, NULL);
    if (!window) fail(4);
    const HDC screen = GetDC(window), memory = CreateCompatibleDC(screen);
    const HBITMAP picture = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &pixels, NULL, 0);
    if (!screen || !memory || !picture || !SelectObject(memory, picture)) fail(5);
    if (!files_work()) fail(1);
    sounds(&out, &header);

    for (unsigned frame = 0;; frame += frame < STILL) {
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) ExitProcess(0);
            TranslateMessage(&m), DispatchMessageW(&m);
        }
        x += (GetAsyncKeyState(VK_RIGHT) < 0) * 4 - (GetAsyncKeyState(VK_LEFT) < 0) * 4;
        y += (GetAsyncKeyState(VK_DOWN) < 0) * 4 - (GetAsyncKeyState(VK_UP) < 0) * 4;
        draw(pixels, x, y, frame);
        add_light(pixels, WIDTH * HEIGHT / 2, (frame & 63) * 0x010101u);
        if (!BitBlt(screen, 0, 0, WIDTH, HEIGHT, memory, 0, 0, SRCCOPY)) fail(7);
        Sleep(16);
    }
}
