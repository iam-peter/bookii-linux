#include "title.h"

#include <algorithm>

void sortByLabel(QList<Title> &titles)
{
    std::sort(titles.begin(), titles.end(), [](const Title &a, const Title &b) {
        const int order = a.label().localeAwareCompare(b.label());
        return order != 0 ? order < 0 : a.mid < b.mid;
    });
}

QString searchText(const Title &title)
{
    QString isbn = title.isbn;
    isbn.remove(u'-').remove(u' ');
    return QStringList{titleNumber(title.mid), title.label(), title.publisher, title.author, title.isbn, isbn}
        .join(u' ').toLower();
}

bool titleMatches(const Title &title, const QString &text)
{
    const QString all = searchText(title);
    const QStringList words = text.toLower().split(u' ', Qt::SkipEmptyParts);
    return std::all_of(words.begin(), words.end(), [&all](const QString &word) { return all.contains(word); });
}
