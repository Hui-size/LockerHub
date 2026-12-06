#include "CsvExport.h"

#include <QFileDialog>
#include <QMessageBox>
#include <QSaveFile>
#include <QTextStream>

namespace {
QString cell(QString value)
{
    qsizetype first = 0;
    while (first < value.size() && (value.at(first).isSpace() || value.at(first) == QChar(0xfeff)))
        ++first;
    const QString formulaPrefixes = QStringLiteral("=+-@＝＋－＠");
    if (value.startsWith('\t') || value.startsWith('\r') || value.startsWith('\n') ||
        (first < value.size() && formulaPrefixes.contains(value.at(first)))) {
        value.prepend('\'');
    }
    value.replace(QStringLiteral("\""), QStringLiteral("\"\""));
    return '"' + value + '"';
}
}

bool CsvExport::save(const QString &path, const QList<QStringList> &rows, QString &error)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        error = file.errorString();
        return false;
    }

    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);
    stream.setGenerateByteOrderMark(true);
    for (const auto &row : rows) {
        QStringList cells;
        for (const auto &field : row)
            cells.append(cell(field));
        stream << cells.join(',') << "\r\n";
    }
    stream.flush();
    if (stream.status() != QTextStream::Ok || !file.commit()) {
        error = file.errorString();
        return false;
    }
    return true;
}

void CsvExport::prompt(QWidget *parent, const QString &fileName, const QList<QStringList> &rows)
{
    QFileDialog dialog(parent, QObject::tr("导出 CSV"), QString{}, QObject::tr("CSV 文件 (*.csv)"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix(QStringLiteral("csv"));
    dialog.selectFile(fileName);
    if (dialog.exec() != QDialog::Accepted)
        return;
    QString error;
    if (!save(dialog.selectedFiles().first(), rows, error))
        QMessageBox::warning(parent, QObject::tr("导出失败"), error);
}
