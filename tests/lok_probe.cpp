// SPDX-License-Identifier: GPL-3.0-or-later
// Diagnostic for new platforms: drives LibreOfficeKit directly, with no Qt in between, and
// prints every callback. Usage: lok_probe <program-dir> <profile-dir> [sleep|pump]
#include <LibreOfficeKit/LibreOfficeKit.hxx>
#include <LibreOfficeKit/LibreOfficeKitEnums.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

static std::atomic<int> g_count{0};
static auto g_start = std::chrono::steady_clock::now();

[[noreturn]] static void quit(int code)
{
    std::fflush(nullptr);
#ifdef _WIN32
    TerminateProcess(GetCurrentProcess(), UINT(code));
#endif
    std::_Exit(code);
}

static double now()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - g_start).count();
}

static void callback(int type, const char *payload, void *data)
{
    ++g_count;
    std::string p = payload ? payload : "";
    for (char &ch : p)
        if (ch == '\n' || ch == '\r')
            ch = ' ';
    if (p.size() > 70)
        p = p.substr(0, 70) + "...";
    std::fprintf(stdout, "%7.2f %s callback %d: %s\n", now(), static_cast<const char *>(data), type, p.c_str());
    std::fflush(stdout);
}

static void wait(double seconds, bool pump)
{
    const double until = now() + seconds;
    while (now() < until) {
#ifdef _WIN32
        if (pump) {
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
#else
        (void)pump;
#endif
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        std::fprintf(stderr, "usage: lok_probe <program-dir> <profile-url> [sleep|pump]\n");
        return 2;
    }
    const bool pump = argc > 3 && std::strcmp(argv[3], "pump") == 0;
    setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("%7.2f init (%s)\n", now(), pump ? "pumping messages" : "sleeping");
    lok::Office *office = lok::lok_cpp_init(argv[1], argv[2]);
    if (!office) {
        std::printf("lok_init failed\n");
        return 1;
    }
    office->setOptionalFeatures(LOK_FEATURE_PART_IN_INVALIDATION_CALLBACK);
    office->registerCallback(callback, const_cast<char *>("office"));
    std::printf("%7.2f version %s\n", now(), office->getVersionInfo());
    lok::Document *doc = office->documentLoad("private:factory/swriter", "");
    std::printf("%7.2f load: %p %s\n", now(), static_cast<void *>(doc), doc ? "" : office->getError());
    if (!doc)
        quit(1);
    doc->initializeForRendering("{}");
    doc->registerCallback(callback, const_cast<char *>("doc"));
    std::printf("%7.2f views %d, view %d\n", now(), doc->getViewsCount(), doc->getView());
    wait(3, pump);
    std::printf("%7.2f callbacks so far %d; typing\n", now(), g_count.load());
    for (const char *c = "Hello"; *c; ++c) {
        doc->postKeyEvent(LOK_KEYEVENT_KEYINPUT, *c, 0);
        doc->postKeyEvent(LOK_KEYEVENT_KEYUP, *c, 0);
    }
    wait(3, pump);
    std::printf("%7.2f callbacks so far %d; select all\n", now(), g_count.load());
    std::string base = argc > 4 ? argv[4] : "probe";
    const auto readFile = [](const std::string &path) {
        std::string text;
        if (FILE *f = std::fopen(path.c_str(), "rb")) {
            char b[512];
            size_t n = std::fread(b, 1, sizeof b - 1, f);
            b[n] = 0;
            text = b;
            std::fclose(f);
        }
        return text;
    };
    // Paths in several spellings, to see which ones saveAs takes here.
    std::string native = base;
#ifdef _WIN32
    for (char &ch : native)
        if (ch == '/')
            ch = '\\';
#endif
    struct Try { const char *tag; std::string url; std::string file; };
    const Try tries[] = {
        {"slash", base + "-slash.txt", base + "-slash.txt"},
        {"native", native + "-native.txt", base + "-native.txt"},
        {"url", "file:///" + base + "-url.txt", base + "-url.txt"},
    };
    for (const Try &t : tries) {
        const bool ok = doc->saveAs(t.url.c_str(), "txt", "");
        std::printf("%7.2f saveAs %s (%s): ok %d, file [%s] error [%s]\n", now(), t.tag, t.url.c_str(), ok, readFile(t.file).c_str(),
                    office->getError() ? office->getError() : "");
    }
    // UNO commands: with and without a "finished" notice, then keyboard selection.
    doc->postUnoCommand(".uno:SelectAll", nullptr, false);
    wait(2, pump);
    std::printf("%7.2f selection type before any further call %d, error [%s]\n", now(), doc->getSelectionType(),
                office->getError() ? office->getError() : "");
    doc->postUnoCommand(".uno:GoToEndOfDoc", nullptr, false);
    for (int i = 0; i < 20; ++i) { // the nudge Penwright uses on Windows
        wait(0.025, pump);
        doc->getView();
    }
    std::printf("%7.2f after GoToEndOfDoc + nudges: selection type %d\n", now(), doc->getSelectionType());
    doc->postUnoCommand(".uno:SelectAll", nullptr, false);
    for (int i = 0; i < 20; ++i) {
        wait(0.025, pump);
        doc->getView();
    }
    char *t1 = doc->getTextSelection("text/plain;charset=utf-8", nullptr);
    std::printf("%7.2f after SelectAll + nudges: [%s], selection type %d\n", now(), t1 ? t1 : "(null)", doc->getSelectionType());
    doc->postKeyEvent(LOK_KEYEVENT_KEYINPUT, 0, 1024 /* END */);
    doc->postKeyEvent(LOK_KEYEVENT_KEYUP, 0, 1024);
    doc->postKeyEvent(LOK_KEYEVENT_KEYINPUT, 0, 1026 | 4096 /* shift+HOME */);
    doc->postKeyEvent(LOK_KEYEVENT_KEYUP, 0, 1026 | 4096);
    wait(2, pump);
    char *t2 = doc->getTextSelection("text/plain;charset=utf-8", nullptr);
    char *t3 = doc->getTextSelection("text/plain;charset=utf-16", nullptr);
    std::printf("%7.2f after shift+Home: utf-8 [%s] utf-16 %s, selection type %d\n", now(), t2 ? t2 : "(null)", t3 ? "non-null" : "(null)",
                doc->getSelectionType());
    doc->postUnoCommand(".uno:Bold", nullptr, true);
    wait(2, pump);
    std::printf("%7.2f callbacks so far %d\n", now(), g_count.load());
    // Switching views makes LibreOffice set its "active frame" again, which UNO commands use.
    const int first = doc->getView();
    const int second = doc->createView();
    doc->setView(second);
    doc->setView(first);
    std::printf("%7.2f made view %d, back on %d\n", now(), second, doc->getView());
    doc->postUnoCommand(".uno:SelectAll", nullptr, true);
    wait(2, pump);
    doc->postKeyEvent(LOK_KEYEVENT_KEYINPUT, 'X', 0);
    doc->postKeyEvent(LOK_KEYEVENT_KEYUP, 'X', 0);
    wait(2, pump);
    {
        const std::string url = "file:///" + base + "-after-views.txt";
        doc->saveAs(url.c_str(), "txt", "");
        std::printf("%7.2f after view switch, SelectAll then X: file [%s] (just X means the command ran)\n", now(),
                    readFile(base + "-after-views.txt").c_str());
    }    char *text = doc->getTextSelection("text/plain;charset=utf-8", nullptr);
    std::printf("%7.2f selection: [%s]\n", now(), text ? text : "(null)");
    long w = 0, h = 0;
    doc->getDocumentSize(&w, &h);
    unsigned char buf[256 * 256 * 4];
    std::memset(buf, 0, sizeof buf);
    doc->paintTile(buf, 256, 256, 0, 0, 3840, 3840);
    int nonWhite = 0;
    for (size_t i = 0; i < sizeof buf; i += 4)
        nonWhite += (buf[i] < 200 || buf[i + 1] < 200 || buf[i + 2] < 200);
    std::printf("%7.2f size %ldx%ld, painted tile has %d dark pixels, callbacks %d\n", now(), w, h, nonWhite, g_count.load());
    quit(text && std::strstr(text, "Hello") ? 0 : 3);
}
