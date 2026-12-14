#ifndef SGAB_ICONS_H
#define SGAB_ICONS_H

#include <QColor>
#include <QIcon>
#include <QString>

// The builder's icons: modern line icons (Lucide, see IconSet) in the theme's colours,
// drawn as vectors so they stay sharp at any DPI and follow the light/dark theme.
namespace Icons {
// new, open, save, undo, redo, addform, ai, excel, check, macros, run, exe, sun, moon,
// designer, data, assistant, app, form, widgets, objects, properties, output, immediate,
// settings, search, help, export, import, report, play, sheet, code, layout, plus, trash
QIcon get(const QString &name);
// the same icon in a given colour (e.g. white on an accent button)
QIcon get(const QString &name, const QColor &color);
// a tile with up to three letters in the given colour
QIcon letters(const QString &text, const QColor &color);
// the app logo (gradient tile with a mark), for the window icon and the header
QIcon logo();
QString lucideName(const QString &name);
}

#endif
