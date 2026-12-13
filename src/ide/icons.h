#ifndef SGAB_ICONS_H
#define SGAB_ICONS_H

#include <QColor>
#include <QIcon>
#include <QString>

// One family of tool bar and tab icons: a soft tinted tile with a line drawing,
// drawn in code so they stay sharp at any DPI and follow the light/dark theme.
namespace Icons {
// new, open, save, undo, redo, addform, ai, excel, check, macros, run, exe,
// sun, moon, designer, data, assistant, app, form
QIcon get(const QString &name);
// a tile with up to three letters in the given colour
QIcon letters(const QString &text, const QColor &color);
}

#endif
