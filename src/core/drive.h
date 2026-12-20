#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

// Finding, mounting and ejecting the pen's drive, with lsblk and udisksctl.
namespace Drive {

// The folder of the connected pen; empty without one
QString findMounted();
// The same, mounting it if the desktop has not done so yet
QString find();
// Writes everything out, then detaches the pen
void eject(const QString &root);

// Devices in lsblk's JSON that are a pen not mounted yet
QList<QString> unmountedPens(const QByteArray &lsblk);

} // namespace Drive
