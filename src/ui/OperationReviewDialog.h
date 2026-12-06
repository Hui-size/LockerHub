#pragma once

#include "../database/LockerRepository.h"
#include <QDialog>

class OperationReviewService;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

class OperationReviewDialog final : public QDialog
{
    Q_OBJECT
public:
    explicit OperationReviewDialog(OperationReviewService *service, QWidget *parent = nullptr);

private:
    void reload();
    void updateSelection();
    void apply(ReviewDecision decision);
    void unlockMaintenance();
    const UncertainOperation *selected() const;

    OperationReviewService *service;
    QTableWidget *table;
    QLabel *detail;
    QLabel *result;
    QLineEdit *reason;
    QPushButton *refresh, *keep, *succeed, *fail, *unlock;
    QList<UncertainOperation> rows;
};
