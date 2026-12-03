#include "DoorPreviewDialog.h"
#include "../widgets/DoorItem.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

DoorPreviewDialog::DoorPreviewDialog(QWidget *parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("doorPreviewDialog"));
    setWindowTitle(tr("柜门动画组件预览"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(12);

    auto *note = new QLabel(tr("组件测试数据。这里的操作只改变预览柜门。"), this);
    layout->addWidget(note);

    auto *context = new QHBoxLayout;
    auto *cabinet = new QComboBox(this);
    cabinet->setObjectName(QStringLiteral("previewCabinet"));
    cabinet->addItems({QStringLiteral("A01"), QStringLiteral("B01")});
    auto *cabinetLabel = new QLabel(tr("预览柜机"), this);
    cabinetLabel->setBuddy(cabinet);
    context->addWidget(cabinetLabel);
    context->addWidget(cabinet);
    context->addStretch();
    auto *status = new QLabel(this);
    status->setObjectName(QStringLiteral("previewFeedback"));
    context->addWidget(status);
    layout->addLayout(context);

    auto *graphics = new QGraphicsView(this);
    graphics->setObjectName(QStringLiteral("previewDoorView"));
    graphics->setAccessibleName(tr("柜门状态样例"));
    graphics->setFocusPolicy(Qt::NoFocus);
    graphics->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    graphics->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    graphics->setRenderHint(QPainter::Antialiasing);
    graphics->setBackgroundBrush(QColor("#253C51"));
    graphics->setFixedSize(360, 192);
    auto *scene = new QGraphicsScene(QRectF(-8, -8, 182, 100), graphics);
    graphics->setScene(scene);
    auto *door = new DoorItem({makeLockerId(QStringLiteral("A01"), 1), 1, LockerSize::Medium,
                               {DoorState::Closed, OccupancyState::Empty, LockerHealth::Normal}, {}});
    door->setAcceptedMouseButtons(Qt::NoButton);
    door->setAcceptHoverEvents(false);
    door->unsetCursor();
    scene->addItem(door);
    graphics->scale(1.8, 1.8);
    layout->addWidget(graphics);

    auto *actions = new QHBoxLayout;
    auto *open = new QPushButton(tr("预览开门"), this);
    auto *close = new QPushButton(tr("预览关门"), this);
    open->setObjectName(QStringLiteral("previewOpen"));
    close->setObjectName(QStringLiteral("previewClose"));
    actions->addWidget(open);
    actions->addWidget(close);
    layout->addLayout(actions);

    auto *flags = new QHBoxLayout;
    auto *pending = new QCheckBox(tr("待应答"), this);
    auto *fault = new QCheckBox(tr("故障"), this);
    auto *offline = new QCheckBox(tr("离线"), this);
    pending->setObjectName(QStringLiteral("previewPending"));
    fault->setObjectName(QStringLiteral("previewFault"));
    offline->setObjectName(QStringLiteral("previewOffline"));
    flags->addWidget(pending);
    flags->addWidget(fault);
    flags->addWidget(offline);
    flags->addStretch();
    layout->addLayout(flags);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->button(QDialogButtonBox::Close)->setText(tr("退出预览"));
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    const auto refresh = [=] {
        status->setText(tr("%1-01 · %2").arg(cabinet->currentText(), door->feedbackText()));
        open->setEnabled(!offline->isChecked());
        close->setEnabled(!offline->isChecked());
    };
    const auto setTarget = [=](bool opened) {
        door->setVisualState({opened, pending->isChecked(), fault->isChecked(), offline->isChecked()});
        refresh();
    };
    connect(open, &QPushButton::clicked, this, [=] { setTarget(true); });
    connect(close, &QPushButton::clicked, this, [=] { setTarget(false); });
    const auto applyFlags = [=] { setTarget(door->visualState().open); };
    for (auto *flag : {pending, fault, offline}) {
        connect(flag, &QCheckBox::toggled, this, applyFlags);
    }
    connect(cabinet, &QComboBox::currentIndexChanged, this, [=] {
        const QSignalBlocker pendingBlocker(pending);
        const QSignalBlocker faultBlocker(fault);
        const QSignalBlocker offlineBlocker(offline);
        pending->setChecked(false);
        fault->setChecked(false);
        offline->setChecked(false);
        // 切换预览柜机时同步清空上一样例的帧位置和提示。
        door->resetVisualState();
        door->setToolTip(tr("%1-01（组件测试数据）").arg(cabinet->currentText()));
        refresh();
    });
    door->setToolTip(tr("%1-01（组件测试数据）").arg(cabinet->currentText()));
    refresh();
}
