#pragma once

#include <QList>
#include <QStringList>

class QWidget;

namespace CsvExport {
bool save(const QString &path, const QList<QStringList> &rows, QString &error);
void prompt(QWidget *parent, const QString &fileName, const QList<QStringList> &rows);
}
