#include "apptheme.hpp"

#include "accent.hpp"
#include "appstyle.hpp"

#include <QApplication>
#include <QFile>
#include <QFontDatabase>
#include <QOperatingSystemVersion>
#include <QPalette>
#include <QStyleHints>

#ifdef Q_OS_LINUX
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVariant>

namespace {
constexpr int k_portalTimeoutMs = 500;   //!< The desktop answers at once, or the start does not wait for it.

//! The accent the desktop is set to, which Qt does not read there; invalid when the desktop tells none.
QColor desktopAccent()
{
    QDBusMessage ask = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
        QStringLiteral("org.freedesktop.portal.Settings"), QStringLiteral("ReadOne"));
    ask << QStringLiteral("org.freedesktop.appearance") << QStringLiteral("accent-color");
    const QDBusMessage answer = QDBusConnection::sessionBus().call(ask, QDBus::Block, k_portalTimeoutMs);
    if (answer.type() != QDBusMessage::ReplyMessage || answer.signature() != QLatin1String("v"))
        return {};
    const auto rgb = answer.arguments().constFirst().value<QDBusVariant>().variant().value<QDBusArgument>();
    if (rgb.currentSignature() != QLatin1String("(ddd)"))
        return {};
    double r = 0, g = 0, b = 0;
    rgb.beginStructure();
    rgb >> r >> g >> b;
    rgb.endStructure();
    const auto within = [](double c) { return c >= 0.0 && c <= 1.0; };   // outside it: no accent is set
    return within(r) && within(g) && within(b) ? QColor::fromRgbF(float(r), float(g), float(b)) : QColor();
}
} // namespace
#endif

void AppTheme::apply(QApplication& app)
{
    // The app is a dark-only design (its stylesheet tints with white over the palette). Left to the OS
    // theme, the plain widgets would follow a light OS setting while the tints stay light — unreadable. Force the dark colour scheme so the native
    // style renders dark regardless of the OS setting, and we keep the platform's own look (on Windows
    // the windows11 style: lighter-grey rounded controls, the accent left-bar on selected rows).
    // Requires Qt 6.8+ (QStyleHints::setColorScheme); the CMake minimum is pinned accordingly.
    //
    // Windows 10's native (windowsvista) style honours no dark scheme — its Win32 controls have no dark
    // theme — so on Win10 the hint below only tints the palette while native-drawn controls, combo
    // popups and menus stay light, an unreadable mix against the dark dialogs. Fusion is fully
    // palette-driven and renders a consistent dark on any Windows version, so fall back to it there.
    // Windows 11 keeps its native windows11 style (stock look), which honours the dark scheme itself.
#ifdef _WIN32
    // PM_FORCE_FUSION (a runtime *environment* variable, not a CMake option) forces the Fusion path so a
    // Win11 dev box can preview the Win10 look — set it under Qt Creator: Projects > Run > Run Environment.
    // Hidden testing switch; harmless when unset.
    const bool forceFusion = qEnvironmentVariableIsSet("PM_FORCE_FUSION");
    const bool nativeDarkCapable = !forceFusion &&
        QOperatingSystemVersion::current() >= QOperatingSystemVersion::Windows11;
#elif defined(Q_OS_MACOS)
    const bool nativeDarkCapable = true;    // honours the scheme itself
#else
    // Linux: whether the scheme darkens anything depends on the desktop, and without one Qt knows it does not.
    // Fusion with our palette looks the same on all of them.
    const bool nativeDarkCapable = false;
#endif

    app.styleHints()->setColorScheme(Qt::ColorScheme::Dark);

    // Menu-bar icon+text proxy over the platform style (QMenuBar shows only one otherwise): the native
    // default where it can render dark (windows11), otherwise Fusion (Win10, Linux). AppStyle
    // inherits QProxyStyle's constructors, so the key selects the wrapped base.
    app.setStyle(nativeDarkCapable ? new AppStyle
                                   : new AppStyle(QStringLiteral("Fusion")));

    // Fusion's own palette is light and the dark-scheme hint above does not darken it on the Win10
    // platform theme, so palette-driven text (menu items, list rows with no explicit colour) renders
    // black on the app's dark chrome — readable only under a selection/hover that paints the OS accent.
    // A palette set directly on the QApplication is not reset by the style, so force an explicit dark one
    // on the Fusion path. The native windows11 path already renders dark from the scheme, so leave it be.
    if (!nativeDarkCapable)
        app.setPalette(fusionDarkPalette());

    // Two accents. Accent stays the system's own: it only breaks the grey and draws a light eye (lines, frames,
    // marks). Highlight is that accent made to read on the dark chrome, with the text on it that reads: it is
    // the one that pulls the eye and contrasts (a fill behind text, a selection, the strip's selection chrome).
    {
        QPalette lifted = app.palette();
        const QColor accent = Accent::readable(lifted.color(QPalette::Accent), lifted.color(QPalette::Window));
        lifted.setColor(QPalette::Highlight, accent);
        lifted.setColor(QPalette::HighlightedText, Accent::textOn(accent));
        app.setPalette(lifted);
    }

    // One stylesheet for the whole application, over whichever style was chosen above. The font of its group
    // titles ships with the application, so they read the same on every system.
    QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/AlegreyaSansSC-Bold.ttf"));
    QFile look(QStringLiteral(":/style.qss"));
    if (look.open(QIODevice::ReadOnly))
        app.setStyleSheet(QString::fromUtf8(look.readAll()));
}

// An explicit dark palette for the Fusion path (Windows 10, Linux). Fusion's own standard palette is
// light, and QStyleHints::setColorScheme(Dark) does not reliably darken it on the Win10 platform
// theme — so palette-driven text (menu items, list rows with no explicit colour) comes out black on
// the app's dark chrome, readable only when a selection/hover paints the OS accent behind it. A
// palette set directly on the QApplication is not reset by the style, so it holds. Only applied on the
// Fusion path; the native windows11 path keeps its own (already-correct) dark palette. The accent is the
// system's, as on the windows11 path, so a selection looks the same on both.
QPalette AppTheme::fusionDarkPalette()
{
    const QColor window (0x2d, 0x2d, 0x2d);
    const QColor base   (0x1e, 0x1e, 0x1e);
    const QColor text   (0xe0, 0xe0, 0xe0);
    const QColor dim    (0x80, 0x80, 0x80);
    // The system's accent, as the platform theme reports it: Fusion's own palette would bring a blue of its own.
    QColor accent = QGuiApplication::palette().color(QPalette::Accent);
#ifdef Q_OS_LINUX
    if (const QColor own = desktopAccent(); own.isValid())
        accent = own;
#endif

    QPalette p(window, window);   // the edges' shades come from it: a plain QPalette leaves them white
    p.setColor(QPalette::Window,          window);
    p.setColor(QPalette::WindowText,      text);
    p.setColor(QPalette::Base,            base);
    p.setColor(QPalette::AlternateBase,   window);
    p.setColor(QPalette::ToolTipBase,     base);
    p.setColor(QPalette::ToolTipText,     text);
    p.setColor(QPalette::Text,            text);
    p.setColor(QPalette::Button,          window);
    p.setColor(QPalette::ButtonText,      text);
    p.setColor(QPalette::BrightText,      QColor(Qt::white));
    p.setColor(QPalette::Link,            accent);
    p.setColor(QPalette::Highlight,       accent);
    p.setColor(QPalette::Accent,          accent);
    p.setColor(QPalette::HighlightedText, QColor(Qt::white));
    p.setColor(QPalette::PlaceholderText, dim);

    p.setColor(QPalette::Disabled, QPalette::Text,       dim);
    p.setColor(QPalette::Disabled, QPalette::WindowText, dim);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, dim);
    return p;
}
