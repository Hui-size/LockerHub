#ifndef LOCKERHUB_PLACEHOLDERPAGE_H
#define LOCKERHUB_PLACEHOLDERPAGE_H

#include <QWidget>

class PlaceholderPage : public QWidget
{
public:
    explicit PlaceholderPage(const QString &title, const QString &description,
                             QWidget *parent = nullptr);
};

#endif
