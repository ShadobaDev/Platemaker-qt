#include "mainwindow.hpp"
#include "apptheme.hpp"
#include "wheelguard.hpp"
#include "numberbox.hpp"
#include "mcpbridge.hpp"
#include "mcpserver.hpp"

#include <QApplication>
#include <QSettings>
#include <QStandardPaths>
#include <QIcon>
#include <QSvgRenderer>
#include <QDebug>

#include <cstdlib>
#include <cstring>
#include <exception>

#ifdef _WIN32
#include <windows.h>

// LOAD_LIBRARY_SEARCH_* live in libloaderapi.h when _WIN32_WINNT >= 0x0602; define them defensively so
// the call compiles regardless of the MinGW headers' target-version defaults.
#ifndef LOAD_LIBRARY_SEARCH_APPLICATION_DIR
#define LOAD_LIBRARY_SEARCH_APPLICATION_DIR 0x00000200
#endif
#ifndef LOAD_LIBRARY_SEARCH_SYSTEM32
#define LOAD_LIBRARY_SEARCH_SYSTEM32 0x00000800
#endif

// Defence-in-depth for an unsigned, DLL-heavy app: strip the current working directory and PATH from
// the default DLL search, leaving only the application dir (our whole bundled closure is co-located
// there — see CMakeLists) and System32. This closes DLL search-order hijacking / planting for every
// DLL loaded *after* this point (Qt plugins, libvips operation DLLs at render time); the exe's static
// imports are already resolved before main() runs, so startup linkage is unaffected. It does NOT stop
// hook-based injection (that would need ProcessExtensionPointDisablePolicy, deliberately deferred — see
// the wiki's Development-Windows-Hardening page) and does NOT affect SmartScreen. Resolved dynamically so this degrades to a
// no-op on pre-Windows-8 hosts instead of failing to load, and sidesteps MinGW header quirks.
static void restrictDllSearchPath()
{
    using SetDefaultDllDirectories_t = BOOL(WINAPI *)(DWORD);
    const HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    const auto setDefaultDllDirectories = kernel32
        ? reinterpret_cast<SetDefaultDllDirectories_t>(
              reinterpret_cast<void *>(GetProcAddress(kernel32, "SetDefaultDllDirectories")))
        : nullptr;

    if (!setDefaultDllDirectories) {
        qWarning("DLL hardening: SetDefaultDllDirectories unavailable (pre-Win8?); search path unchanged.");
        return;
    }
    if (setDefaultDllDirectories(LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32))
        qDebug("DLL hardening: default search path restricted to application dir + System32.");
    else
        qWarning("DLL hardening: SetDefaultDllDirectories failed (GetLastError=%lu).", GetLastError());
}
#endif // _WIN32

// Injected by CMake (target_compile_definitions); fallback keeps main.cpp buildable.
#ifndef PLATEMAKER_GUI_VERSION
#define PLATEMAKER_GUI_VERSION "unknown"
#endif


int main(int argc, char *argv[])
{
#ifdef _WIN32
    // First thing in main(): must precede any post-main dynamic DLL load (Qt plugins, libvips ops).
    restrictDllSearchPath();
#endif


    // Log the in-flight C++ exception on a terminate() — an uncaught exception escaping a slot / the
    // event loop, a noexcept violation, or a pure-virtual call — so it lands in the Qt log / debugger
    // output instead of a silent abort. Cheap C++-side hygiene; it does NOT catch a
    // hardware fault such as a segfault (that is an OS signal / SEH, not a C++ exception).
    std::set_terminate([] {
        if (std::exception_ptr e = std::current_exception()) {
            try { std::rethrow_exception(e); }
            catch (const std::exception& ex) { qCritical("Fatal: unhandled exception: %s", ex.what()); }
            catch (...)                       { qCritical("Fatal: unhandled non-standard exception."); }
        } else {
            qCritical("Fatal: terminate() called with no active exception.");
        }
        std::abort();
    });

    // Started by an AI assistant's MCP client: a bridge to the open application, with no window of its own.
    if (argc > 1 && std::strcmp(argv[1], McpBridge::k_option) == 0)
        return runMcpBridge();

    QApplication a(argc, argv);

    // Anchor Qt6Svg.dll as a load-time dependency of this executable. SVG is reached only at runtime,
    // through Qt's qsvg image / qsvgicon iconengine plugins (the menu-bar icons, the tab close-X, any
    // ":/...svg"), so nothing here references a Qt6Svg symbol: the linker imports only Qt6Core/Gui/Widgets
    // and Qt6Svg.dll would be pulled in lazily, when those plugins first load. But restrictDllSearchPath()
    // above has by then stripped PATH, and Qt6Svg.dll lives in the Qt bin dir (reached via PATH), not the
    // app dir of a non-deployed build — so Windows can no longer find it, the qsvg plugins silently fail to
    // load, and every SVG renders blank. Constructing a QSvgRenderer forces Qt6Svg.dll to be a load-time
    // import, resolved at process start (before the hardening) exactly like the other Qt DLLs, so it is
    // already in memory when the plugins load. Deployed builds co-locate it in the app dir; this also
    // covers the dev run straight from the build directory. (qsvgicon.dll imports Qt6Svg.dll — verified.)
    { QSvgRenderer qtSvgLoadTimeAnchor; Q_UNUSED(qtSvgLoadTimeAnchor); }

    AppTheme::apply(a);

    // App identity + storage backend for QSettings. With IniFormat, settings
    // land in a real file under the OS app-config dir on every platform:
    //   Windows: %APPDATA%/Platemaker/Platemaker.ini
    //   Linux:   ~/.config/Platemaker/Platemaker.ini
    // After this, a default-constructed QSettings everywhere resolves here.
    QCoreApplication::setOrganizationName("Platemaker");
    QCoreApplication::setApplicationName("Platemaker");
    QGuiApplication::setDesktopFileName(QStringLiteral("platemaker"));   // Linux: whose icon and name the dock shows
    QCoreApplication::setApplicationVersion(QStringLiteral(PLATEMAKER_GUI_VERSION));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    if (McpSettings::stage()) {
        // Nothing of the author's: its settings in the folder given, its own data (profile library, locks) apart, and
        // Qt's file and colour dialogs, which an assistant can see and press, in place of the system's.
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, qEnvironmentVariable(McpSettings::k_stageVariable));
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    }
    // Load from the compiled Qt resource, not a filesystem path: a relative path resolves against
    // the working directory, so it silently yielded a null icon whenever the app was launched from
    // anywhere but the install folder (the About dialog's icon band exposed the failure). The .ico
    // carries all sizes, so the taskbar/window and the 64px About pixmap both come from one asset.
    a.setWindowIcon(QIcon(QStringLiteral(":/icons/app")));
    a.installEventFilter(new WheelGuard(&a));   // a scroll gesture stays on what it started on
    a.installEventFilter(new NumberBox::Filter(&a));   // a strip-editor number box: text centred, a drag sets it
    MainWindow w;
    w.show();
    return QApplication::exec();
}
