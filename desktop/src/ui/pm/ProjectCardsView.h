#pragma once

#include "core/Models.h"

#include <QGridLayout>
#include <QWidget>
#include <unordered_map>
#include <vector>

namespace codelabe::ui {

class ProjectCardsView : public QWidget {
    Q_OBJECT
public:
    explicit ProjectCardsView(QWidget* parent = nullptr);

    void setProjects(
        const std::vector<core::Project>& projects,
        const std::unordered_map<int64_t, int>& driftedCountByProject
    );

signals:
    void projectOpened(int64_t projectId);

private:
    QGridLayout* grid_{nullptr};
};

} // namespace codelabe::ui
