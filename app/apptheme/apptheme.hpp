#ifndef APPTHEME_HPP
#define APPTHEME_HPP

class QApplication;
class QPalette;

/**
 * \brief The application's look, set once at start: the dark scheme, the style, the palette, the accent, the
 * bundled title font and the application stylesheet.
 */
class AppTheme
{
public:
    AppTheme() = delete;

    //! Sets the look on @p app. Call once, after the QApplication exists and before any window is made.
    static void apply(QApplication& app);

private:
    //! The dark palette of the Fusion path; see apply().
    static QPalette fusionDarkPalette();
};

#endif // APPTHEME_HPP
