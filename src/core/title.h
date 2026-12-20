#pragma once

#include "common.h"

#include <QList>
#include <QMap>

// A title, either on the pen or in the online catalogue.
struct Title
{
    int mid = 0;
    QString name;
    QString publisher;
    QString author;
    QString isbn;
    QString kind;
    QString area = QStringLiteral("en");
    std::optional<int> version;
    int volume = 0;
    QString coverUrl; // as in the pen's info file, not a usable address
    std::optional<int> publisherId;
    qint64 size = 0;
    bool hasAudio = false;

    QString label() const { return name.isEmpty() ? QStringLiteral("Title ") + titleNumber(mid) : name; }
};

using TitleMap = QMap<int, Title>;

// By name, as lists show them
void sortByLabel(QList<Title> &titles);
// Whether every word of `text` is in the number, name, publisher, author or
// ISBN (with or without its hyphens)
bool titleMatches(const Title &title, const QString &text);
QString searchText(const Title &title);
