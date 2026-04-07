#include "mainwindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QPalette>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>

namespace {
QColor parseKdeColor(const QString &raw) {
    const QStringList parts = raw.split(',', Qt::SkipEmptyParts);
    if (parts.size() < 3) {
        return QColor();
    }

    bool okR = false;
    bool okG = false;
    bool okB = false;
    const int r = parts[0].trimmed().toInt(&okR);
    const int g = parts[1].trimmed().toInt(&okG);
    const int b = parts[2].trimmed().toInt(&okB);

    if (!okR || !okG || !okB) {
        return QColor();
    }

    return QColor(r, g, b);
}

void applyRoleFromKde(QPalette &palette, QSettings &settings, const QString &groupName,
                      const QString &key, QPalette::ColorRole role) {
    settings.beginGroup(groupName);
    const QColor color = parseKdeColor(settings.value(key).toString());
    settings.endGroup();

    if (!color.isValid()) {
        return;
    }

    palette.setColor(QPalette::Active, role, color);
    palette.setColor(QPalette::Inactive, role, color);
    palette.setColor(QPalette::Disabled, role, color);
}

void applyKdePaletteFallback(QApplication &app) {
    const QString kdeGlobalsPath = QDir::homePath() + "/.config/kdeglobals";
    if (!QFileInfo::exists(kdeGlobalsPath)) {
        return;
    }

    QSettings settings(kdeGlobalsPath, QSettings::IniFormat);
    QPalette palette = app.palette();

    applyRoleFromKde(palette, settings, "Colors:Window", "BackgroundNormal", QPalette::Window);
    applyRoleFromKde(palette, settings, "Colors:Window", "ForegroundNormal", QPalette::WindowText);

    applyRoleFromKde(palette, settings, "Colors:View", "BackgroundNormal", QPalette::Base);
    applyRoleFromKde(palette, settings, "Colors:View", "ForegroundNormal", QPalette::Text);

    applyRoleFromKde(palette, settings, "Colors:Button", "BackgroundNormal", QPalette::Button);
    applyRoleFromKde(palette, settings, "Colors:Button", "ForegroundNormal", QPalette::ButtonText);

    applyRoleFromKde(palette, settings, "Colors:Selection", "BackgroundNormal", QPalette::Highlight);
    applyRoleFromKde(palette, settings, "Colors:Selection", "ForegroundNormal", QPalette::HighlightedText);

    applyRoleFromKde(palette, settings, "Colors:Tooltip", "BackgroundNormal", QPalette::ToolTipBase);
    applyRoleFromKde(palette, settings, "Colors:Tooltip", "ForegroundNormal", QPalette::ToolTipText);

    app.setPalette(palette);
}
} // namespace

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    app.setDesktopSettingsAware(true);
    app.setApplicationName("Lembrei Desktop");

    QCommandLineParser parser;
    parser.setApplicationDescription("Lembrei Desktop");
    parser.addHelpOption();
    QCommandLineOption startHiddenOption("start-hidden", "Inicia em segundo plano sem abrir janela.");
    parser.addOption(startHiddenOption);
    parser.process(app);

    const QString lockPath = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                             + "/lembrei-desktop.lock";
    QLockFile instanceLock(lockPath);
    instanceLock.setStaleLockTime(30000);
    if (!instanceLock.tryLock(100)) {
        return 0;
    }

    applyKdePaletteFallback(app);

    MainWindow window;
    window.resize(840, 560);
    if (!parser.isSet(startHiddenOption)) {
        window.show();
    }

    return app.exec();
}
