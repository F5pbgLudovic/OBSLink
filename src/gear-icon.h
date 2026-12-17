// roue dentee dessinee, partagee par les docks de chat et le bouton de reglages des cibles
#pragma once
#include <QColor>
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>
#include <cmath>

// roue dentee dessinee (la police ne contient pas toujours le symbole) ; couleur = texte des boutons du theme
inline QIcon GearIcon(const QColor& col)
{
    const int S = 48; // 24 px a l'echelle 2
    QPixmap pm(S, S);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const double c = S / 2.0, ro = 21.0, ri = 15.5, hole = 6.5;
    const int teeth = 8;
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    for (int i = 0; i < teeth; i++) {
        double a = i * 2 * 3.14159265358979323846 / teeth, w1 = 3.14159265358979323846 / teeth * 0.52, w2 = 3.14159265358979323846 / teeth * 0.36;
        QPointF pts[4] = {
            {c + ri * std::cos(a - w1), c + ri * std::sin(a - w1)}, {c + ro * std::cos(a - w2), c + ro * std::sin(a - w2)},
            {c + ro * std::cos(a + w2), c + ro * std::sin(a + w2)}, {c + ri * std::cos(a + w1), c + ri * std::sin(a + w1)}};
        QPainterPath t;
        t.addPolygon(QPolygonF(QVector<QPointF>(pts, pts + 4)));
        t.closeSubpath();
        path = path.united(t);
    }
    QPainterPath body;
    body.addEllipse(QPointF(c, c), ri + 0.5, ri + 0.5);
    path = path.united(body);
    QPainterPath h;
    h.addEllipse(QPointF(c, c), hole, hole);
    path = path.subtracted(h);
    p.setPen(Qt::NoPen);
    // fillPath : setBrush() est inline dans Qt 6.11 et importe des symboles absents des Qt anciens (OBS < 30)
    p.fillPath(path, QBrush(col));
    p.end();
    return QIcon(pm);
}
