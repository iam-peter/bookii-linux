#pragma once

#include <QStringList>
#include <QTextStream>

// The command line: bookii sync, bookii list and so on. Returns the exit code.
int runCli(const QStringList &arguments, QTextStream &out, QTextStream &err);
