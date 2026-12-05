#pragma once

#include "../database/LockerRepository.h"

#include <QDialog>

class CommandTracker;
class QLabel;
class QPushButton;
class QTableWidget;

class ParcelReviewDialog final : public QDialog
{
    Q_OBJECT

public:
    ParcelReviewDialog(LockerRepository *repository, CommandTracker *commands, QWidget *parent = nullptr);

private:
    void reload();
    void refreshSelection();
    void discardSelected();
    LockerRepository *repository;
    CommandTracker *commands;
    QTableWidget *table;
    QPushButton *discard;
    QLabel *hint;
    QLabel *result;
    QList<ParcelReview> entries;
};
