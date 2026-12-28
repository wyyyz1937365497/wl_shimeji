#pragma once

#include "theme.h"

#include <QAbstractButton>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

// Material 3 / Noctalia pill toggle switch
class NoctaliaSwitch : public QAbstractButton {
    Q_OBJECT
public:
    explicit NoctaliaSwitch(QWidget *parent = nullptr) : QAbstractButton(parent) {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFixedSize(44, 24);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const bool on = isChecked();
        const QRectF track(1, 1, width() - 2, height() - 2);
        p.setPen(QPen(on ? QColor(NoctaliaTheme::Primary) : QColor(NoctaliaTheme::Border), 1.2));
        p.setBrush(on ? QColor(NoctaliaTheme::SwitchTrackOn) : QColor(NoctaliaTheme::SwitchTrackOff));
        p.drawRoundedRect(track, 11, 11);

        const qreal knobSize = on ? 16.0 : 14.0;
        const qreal cy = height() / 2.0;
        const qreal cx = on ? (width() - 12.0) : 12.0;
        p.setPen(Qt::NoPen);
        p.setBrush(on ? QColor("#faf4ff") : QColor(NoctaliaTheme::TextSecondary));
        p.drawEllipse(QPointF(cx, cy), knobSize / 2.0, knobSize / 2.0);
    }
};

// Noctalia rounded segmented pill control (e.g. "深色 | 浅色 | 自动")
class NoctaliaSegmentedControl : public QFrame {
    Q_OBJECT
public:
    explicit NoctaliaSegmentedControl(const QStringList &labels, QWidget *parent = nullptr)
        : QFrame(parent) {
        setObjectName("noctaliaSegmentBox");
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(3, 3, 3, 3);
        layout->setSpacing(2);

        for (int i = 0; i < labels.size(); ++i) {
            auto *btn = new QPushButton(labels[i], this);
            btn->setCheckable(true);
            btn->setCursor(Qt::PointingHandCursor);
            btn->setProperty("segmentBtn", true);
            connect(btn, &QPushButton::clicked, this, [this, i]() {
                setCurrentIndex(i);
                emit currentIndexChanged(i);
            });
            m_buttons.append(btn);
            layout->addWidget(btn);
        }
        if (!m_buttons.isEmpty()) {
            setCurrentIndex(0);
        }
    }

    int currentIndex() const { return m_index; }
    QString currentText() const {
        return (m_index >= 0 && m_index < m_buttons.size()) ? m_buttons[m_index]->text() : QString();
    }

    void setCurrentIndex(int index) {
        if (index < 0 || index >= m_buttons.size()) return;
        m_index = index;
        for (int i = 0; i < m_buttons.size(); ++i) {
            m_buttons[i]->setChecked(i == index);
        }
    }

signals:
    void currentIndexChanged(int index);

private:
    QList<QPushButton *> m_buttons;
    int m_index = 0;
};

// Setting row: Title + muted description on left, control on right
class NoctaliaSettingRow : public QWidget {
    Q_OBJECT
public:
    NoctaliaSettingRow(const QString &title, const QString &desc,
                       QWidget *control, QWidget *parent = nullptr)
        : QWidget(parent), m_searchKey((title + " " + desc).toLower()) {
        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(0, 6, 0, 6);
        row->setSpacing(16);

        auto *textCol = new QVBoxLayout();
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(2);

        auto *tLabel = new QLabel(title, this);
        tLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 13px; font-weight: 600;")
                                  .arg(NoctaliaTheme::TextPrimary));
        textCol->addWidget(tLabel);

        if (!desc.isEmpty()) {
            auto *dLabel = new QLabel(desc, this);
            dLabel->setWordWrap(true);
            dLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 11px;")
                                      .arg(NoctaliaTheme::TextSecondary));
            textCol->addWidget(dLabel);
        }

        row->addLayout(textCol, 1);
        if (control) {
            row->addWidget(control, 0, Qt::AlignVCenter);
        }
    }

    bool matchesQuery(const QString &q) const {
        return q.isEmpty() || m_searchKey.contains(q.toLower());
    }

private:
    QString m_searchKey;
};

// Rounded Noctalia section card with header title
class NoctaliaCard : public QFrame {
    Q_OBJECT
public:
    explicit NoctaliaCard(const QString &title, QWidget *parent = nullptr) : QFrame(parent) {
        setObjectName("noctaliaCard");
        m_layout = new QVBoxLayout(this);
        m_layout->setContentsMargins(16, 14, 16, 14);
        m_layout->setSpacing(8);

        if (!title.isEmpty()) {
            auto *hdr = new QLabel(title, this);
            hdr->setStyleSheet(QStringLiteral("color: %1; font-size: 13px; font-weight: 700; padding-bottom: 4px;")
                                   .arg(NoctaliaTheme::TextPrimary));
            m_layout->addWidget(hdr);
        }
    }

    void addRow(NoctaliaSettingRow *row) {
        m_rows.append(row);
        m_layout->addWidget(row);
    }

    void addWidget(QWidget *w) { m_layout->addWidget(w); }

    bool applyFilter(const QString &q) {
        if (m_rows.isEmpty()) return true;
        bool anyVisible = false;
        for (auto *r : m_rows) {
            bool match = r->matchesQuery(q);
            r->setVisible(match);
            if (match) anyVisible = true;
        }
        setVisible(anyVisible);
        return anyVisible;
    }

private:
    QVBoxLayout *m_layout = nullptr;
    QList<NoctaliaSettingRow *> m_rows;
};
