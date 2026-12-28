#pragma once
#include <QObject>
#include <QVariantList>
#include <QJsonObject>
#include <QJsonArray>

// Offline editor for the flat schema-2 record array. Never stages a transfer.
class MachineDraft : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString path MEMBER path CONSTANT)
    Q_PROPERTY(QVariantMap previewLayout MEMBER previewLayout NOTIFY changed)
    Q_PROPERTY(QVariantList sections MEMBER sections NOTIFY changed)
    Q_PROPERTY(QString notice MEMBER notice NOTIFY changed)
    Q_PROPERTY(int edits READ edits NOTIFY changed)
public:
    explicit MachineDraft(QString fileName);
    QJsonArray savedRecords() const;
    int edits() const { return changes.size(); }
    Q_INVOKABLE bool reload();
    Q_INVOKABLE bool save();
    Q_INVOKABLE bool setValue(int index, QString token);
signals:
    void changed();
private:
    struct Field {
        int section, row, start, length;
        QString key;
        bool boolean;
    };
    QString path, source, notice;
    QJsonArray saved;
    QVariantList sections;
    QVariantMap previewLayout;
    QList<Field> fields;
    QMap<int,QString> changes;
    bool report(QString text, bool ok=false);
    bool parse(const QString &text);
};
