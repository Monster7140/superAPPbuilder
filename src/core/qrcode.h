#pragma once
// QR codes, offline: making them (black and white, coloured, or three layers in one coloured code)
// and reading them from any picture. The widgets are in qrwidgets.h, the script object is "qr".
//
// Three-layer codes ("layers") print three ordinary codes on top of each other, one in each of the inks
// cyan, magenta and yellow, so one code of the same size holds three times the text. Only this app
// reads them; phones read the black and white and the coloured ones.
#include <QColor>
#include <QImage>
#include <QPolygonF>
#include <QString>
#include <QVector>

class QPainter;

namespace Qr {

enum ColorMode { BlackWhite, Color, Layers };
ColorMode modeFrom(const QString &name);          // "blackWhite", "color", "layers"

struct Style {
    ColorMode mode = BlackWhite;
    // Color only:
    QColor code = QColor(0x1E, 0x3A, 0x8A);
    QColor code2;                                 // the code fades from code to code2 (invalid = one colour)
    QColor eyes;                                  // the three corner squares (invalid = like the code)
    QColor back = QColor(Qt::white);
    // every mode:
    QString shape = QStringLiteral("square");     // square, rounded, dots
    QImage logo;                                  // drawn in the middle
    QString level = QStringLiteral("auto");       // error correction: auto, L, M, Q, H
};

// The squares of a code, without the empty border
struct Symbol {
    int size = 0;                                 // squares per side; 0 = no code
    int version = 0;
    QVector<QVector<bool> > layers;               // one, or three (cyan, magenta, yellow); size * size each
    bool isNull() const { return size == 0; }
    bool dark(int layer, int x, int y) const { return layers.at(layer).at(y * size + x); }
};

Symbol encode(const QString &text, const Style &style, QString *error = 0);
// Draws the code with its empty border (4 squares) as big as fits in the middle of rect.
void paint(QPainter *p, const QRectF &rect, const Symbol &symbol, const Style &style);
QImage image(const QString &text, const Style &style, int pixels = 512, QString *error = 0);
// Why cameras may fail to read these colours; empty = fine
QString colorProblem(const Style &style);

struct Found {
    QString text;
    QPolygonF corners;                            // in the picture, 0 ... 1
    bool layered = false;
};

// Everything: colours, light on dark, uneven light, small and big pictures. all = false stops at the first code.
QVector<Found> read(const QImage &picture, bool all = true);
// One camera picture, quickly: looks at the brightness each time and at the colours in turn (turn = 0, 1, 2 ...).
QVector<Found> readFrame(const QImage &picture, int turn);

} // namespace Qr
