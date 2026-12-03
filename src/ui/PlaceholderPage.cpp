#include "PlaceholderPage.h"

#include <QFrame>
#include <QLabel>
#include <QVBoxLayout>

PlaceholderPage::PlaceholderPage(const QString &title, const QString &description, QWidget *parent)
    : QWidget(parent)
{
    auto *surface = new QFrame(this);
    surface->setObjectName(QStringLiteral("workspaceSurface"));

    auto *titleLabel = new QLabel(title, surface);
    titleLabel->setObjectName(QStringLiteral("pageTitle"));

    auto *descriptionLabel = new QLabel(description, surface);
    descriptionLabel->setObjectName(QStringLiteral("pageDescription"));
    descriptionLabel->setWordWrap(true);

    auto *statusLabel = new QLabel(tr("待实现"), surface);
    statusLabel->setObjectName(QStringLiteral("pageStatus"));

    auto *surfaceLayout = new QVBoxLayout(surface);
    surfaceLayout->setContentsMargins(32, 32, 32, 32);
    surfaceLayout->setSpacing(8);
    surfaceLayout->addWidget(titleLabel);
    surfaceLayout->addWidget(descriptionLabel);
    surfaceLayout->addStretch();
    surfaceLayout->addWidget(statusLabel, 0, Qt::AlignHCenter);
    surfaceLayout->addStretch();

    auto *pageLayout = new QVBoxLayout(this);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    pageLayout->addWidget(surface);
}
