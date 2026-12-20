#pragma once

#include <QAbstractListModel>
#include <QSet>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// The rows of a list as the window shows them: filtered by words, sorted by
// a column, several of them chosen. Every row is a map with the model's roles,
// an "id" that stays the same when the list is read again, and "search", the
// lower-case text the filter looks in.
class RowModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Comes from PenManager")
    Q_PROPERTY(int count READ count NOTIFY rowsChanged FINAL)
    Q_PROPERTY(int total READ total NOTIFY rowsChanged FINAL)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged FINAL)
    Q_PROPERTY(QString sortKey READ sortKey NOTIFY sortChanged FINAL)
    Q_PROPERTY(bool descending READ descending NOTIFY sortChanged FINAL)
    // The chosen rows' ids and, when there is exactly one, that row
    Q_PROPERTY(QVariantList selected READ selected NOTIFY selectionChanged FINAL)
    Q_PROPERTY(QVariantMap current READ current NOTIFY selectionChanged FINAL)

public:
    RowModel(const QStringList &roles, const QString &sortKey, QObject *parent = nullptr);

    void setRows(const QList<QVariantMap> &rows);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return int(m_shown.size()); }
    int total() const { return int(m_rows.size()); }
    QString filter() const { return m_filter; }
    void setFilter(const QString &filter);
    QString sortKey() const { return m_sortKey; }
    bool descending() const { return m_descending; }
    QVariantList selected() const;
    QVariantMap current() const;
    Q_INVOKABLE QStringList selectedNames() const;

    // A click: alone, with Ctrl (adds or takes away), with Shift (a range)
    Q_INVOKABLE void select(int row, bool toggle = false, bool range = false);
    // The same with the modifier keys held right now
    Q_INVOKABLE void click(int row);
    // With the arrow keys; the row it went to, or -1
    Q_INVOKABLE int move(int by);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    // By a column; the same one again turns the order around
    Q_INVOKABLE void sortBy(const QString &key);

signals:
    void rowsChanged();
    void filterChanged();
    void sortChanged();
    void selectionChanged();

private:
    enum { SelectedRole = Qt::UserRole, FirstRole };

    void arrange();
    void selectionDidChange();

    QStringList m_roles;
    QList<QVariantMap> m_rows;
    QList<int> m_shown; // rows of m_rows, filtered and sorted
    QSet<QString> m_selected;
    QString m_filter;
    QString m_sortKey;
    bool m_descending = false;
    int m_anchor = -1; // where a range starts
};
