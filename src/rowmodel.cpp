#include "rowmodel.h"

#include <QCollator>
#include <QGuiApplication>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace {
QString idOf(const QVariantMap &row) { return row.value(u"id"_s).toString(); }
}

RowModel::RowModel(const QStringList &roles, const QString &sortKey, QObject *parent)
    : QAbstractListModel(parent), m_roles(roles), m_sortKey(sortKey)
{
}

void RowModel::setRows(const QList<QVariantMap> &rows)
{
    if (rows == m_rows)
        return; // keeps the place in the list
    m_rows = rows;
    QSet<QString> still;
    for (const QVariantMap &row : rows) {
        if (m_selected.contains(idOf(row)))
            still.insert(idOf(row));
    }
    m_selected = still;
    arrange();
    emit selectionChanged();
}

void RowModel::arrange()
{
    beginResetModel();
    m_shown.clear();
    m_anchor = -1;
    const QStringList words = m_filter.toLower().split(u' ', Qt::SkipEmptyParts);
    for (int i = 0; i < m_rows.size(); ++i) {
        const QString text = m_rows[i].value(u"search"_s).toString();
        if (std::all_of(words.begin(), words.end(), [&text](const QString &word) { return text.contains(word); }))
            m_shown.append(i);
    }
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::stable_sort(m_shown.begin(), m_shown.end(), [this, &collator](int a, int b) {
        if (m_descending)
            std::swap(a, b);
        const QVariant left = m_rows[a].value(m_sortKey), right = m_rows[b].value(m_sortKey);
        if (left.typeId() == QMetaType::QString)
            return collator.compare(left.toString(), right.toString()) < 0;
        return left.toLongLong() < right.toLongLong();
    });
    endResetModel();
    emit rowsChanged();
}

int RowModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : count(); }

QVariant RowModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
        return {};
    const QVariantMap &row = m_rows[m_shown[index.row()]];
    if (role == SelectedRole)
        return m_selected.contains(idOf(row));
    return role >= FirstRole && role < FirstRole + m_roles.size() ? row.value(m_roles[role - FirstRole]) : QVariant();
}

QHash<int, QByteArray> RowModel::roleNames() const
{
    QHash<int, QByteArray> names{{SelectedRole, "selected"}};
    for (int i = 0; i < m_roles.size(); ++i)
        names.insert(FirstRole + i, m_roles[i].toUtf8());
    return names;
}

void RowModel::setFilter(const QString &filter)
{
    if (filter == m_filter)
        return;
    m_filter = filter;
    emit filterChanged();
    arrange();
    // What is no longer seen must not be acted on
    clearSelection();
}

void RowModel::sortBy(const QString &key)
{
    m_descending = key == m_sortKey && !m_descending;
    m_sortKey = key;
    emit sortChanged();
    arrange();
}

QVariantList RowModel::selected() const
{
    QVariantList ids;
    for (const int i : m_shown) {
        if (m_selected.contains(idOf(m_rows[i])))
            ids.append(m_rows[i].value(u"id"_s));
    }
    return ids;
}

QStringList RowModel::selectedNames() const
{
    QStringList names;
    for (const int i : m_shown) {
        if (m_selected.contains(idOf(m_rows[i])))
            names.append(m_rows[i].value(u"name"_s).toString());
    }
    return names;
}

QVariantMap RowModel::current() const
{
    if (m_selected.size() == 1) {
        for (const QVariantMap &row : m_rows) {
            if (m_selected.contains(idOf(row)))
                return row;
        }
    }
    return {};
}

void RowModel::selectionDidChange()
{
    if (count() > 0)
        emit dataChanged(index(0), index(count() - 1), {SelectedRole});
    emit selectionChanged();
}

void RowModel::select(int row, bool toggle, bool range)
{
    if (row < 0 || row >= count())
        return;
    const QString id = idOf(m_rows[m_shown[row]]);
    if (range && m_anchor >= 0) {
        m_selected.clear();
        for (int i = std::min(row, m_anchor); i <= std::max(row, m_anchor); ++i)
            m_selected.insert(idOf(m_rows[m_shown[i]]));
    } else {
        if (!toggle)
            m_selected.clear();
        if (!(toggle && m_selected.remove(id)))
            m_selected.insert(id);
        m_anchor = row;
    }
    selectionDidChange();
}

void RowModel::click(int row)
{
    const Qt::KeyboardModifiers held = QGuiApplication::keyboardModifiers();
    select(row, held & Qt::ControlModifier, held & Qt::ShiftModifier);
}

int RowModel::move(int by)
{
    if (count() == 0)
        return -1;
    const int row = m_anchor < 0 ? (by > 0 ? 0 : count() - 1) : std::clamp(m_anchor + by, 0, count() - 1);
    select(row);
    return row;
}

void RowModel::selectAll()
{
    for (const int i : std::as_const(m_shown))
        m_selected.insert(idOf(m_rows[i]));
    selectionDidChange();
}

void RowModel::clearSelection()
{
    if (m_selected.isEmpty())
        return;
    m_selected.clear();
    selectionDidChange();
}
