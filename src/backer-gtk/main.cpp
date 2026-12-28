#include "katla/core/core.h"
#include "katla/core/string-utils.h"

#include "katla/gtk/gtk-application.h"
#include "katla/gtk/gtk-column.h"
#include "katla/gtk/gtk-list-view.h"
#include "katla/gtk/gtk-row.h"
#include "katla/gtk/gtk-text-impl.h"

#include "libbacker/dir-group-set.h"
#include "libbacker/file-data.h"

#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace {

using DuplicateGroups = std::vector<std::vector<std::shared_ptr<backer::FileSystemEntry>>>;

// GTK only accepts valid UTF-8, which file names don't have to be
std::string displayPath(const std::string& path)
{
    std::unique_ptr<char, decltype(&g_free)> name(g_filename_display_name(path.c_str()), g_free);
    return name.get();
}

std::shared_ptr<katla::GtkTextImpl> createLabel(const std::string& text)
{
    auto label = std::make_shared<katla::GtkTextImpl>();
    label->updateText({text});
    label->init();
    return label;
}

std::shared_ptr<katla::GtkListView> createListView()
{
    auto listView = std::make_shared<katla::GtkListView>();
    listView->init();
    listView->show();
    return listView;
}

std::shared_ptr<katla::GtkRow> createRow(const std::string& text)
{
    auto row = std::make_shared<katla::GtkRow>();
    row->updateContainer({
        .children = {katla::ContainerChild{.child = createLabel(text), .expand = true, .fill = true}}
    });
    row->init();
    row->show();
    return row;
}

class MainWindow {
public:
    MainWindow(katla::GtkApplication& application, std::string path) : m_application(application), m_path(std::move(path)) {}

    void create()
    {
        m_window = m_application.createWindow("Backer", {800, 600});

        m_status = createLabel(katla::format("Scanning {} ...", displayPath(m_path)));
        gtk_label_set_line_wrap(GTK_LABEL(m_status->handle()), true);
        gtk_label_set_selectable(GTK_LABEL(m_status->handle()), true);

        m_groupList = createListView();
        m_copyList = createListView();

        auto column = std::make_shared<katla::GtkColumn>();
        column->init();
        column->updateContainer({
            .children = {
                katla::ContainerChild{.child = m_status},
                katla::ContainerChild{.child = m_groupList, .expand = true, .fill = true},
                katla::ContainerChild{.child = createLabel("Copies of the selected directory:")},
                katla::ContainerChild{.child = m_copyList, .expand = false, .fill = true, .height = 200}
            }
        });
        m_window->updateContainer({.children = {katla::ContainerChild{.child = column}}});

        m_groupList->onRowSelected([this](int index) { showCopies(index); });
    }

    void showAndScan()
    {
        m_window->show();

        // Activate is called again when the application is started a second time
        if (m_scanStarted) {
            return;
        }
        m_scanStarted = true;

        // The scan blocks the user interface, so give the window time to appear first
        g_timeout_add(100, [](gpointer self) -> gboolean {
            static_cast<MainWindow*>(self)->scan();
            return G_SOURCE_REMOVE;
        }, this);
    }

private:
    // Called by GTK, which is C code, so exceptions may not escape from here
    void scan()
    {
        try {
            m_groups = backer::DirGroupSet::createFromPath(m_path, true).duplicateGroups();
        } catch (const std::exception& ex) {
            m_status->updateText({katla::format("Scanning {} failed: {}", displayPath(m_path), displayPath(ex.what()))});
            return;
        }

        if (m_groups.empty()) {
            m_status->updateText({katla::format("No duplicate directories found in {}", displayPath(m_path))});
            return;
        }

        m_status->updateText({katla::format("Duplicate directories in {}: {}", displayPath(m_path), m_groups.size())});
        for (const auto& group : m_groups) {
            m_groupList->addWidget(createRow(katla::format("{}  ({} copies, {} each)",
                displayPath(group.front()->relativePath),
                group.size(),
                katla::string::humanFileSize(group.front()->size))));
        }
        m_groupList->show();
    }

    void showCopies(int index)
    {
        m_copyList->clear();

        // Index is -1 when nothing is selected
        if (index < 0 || static_cast<size_t>(index) >= m_groups.size()) {
            return;
        }

        for (const auto& entry : m_groups[index]) {
            m_copyList->addWidget(createRow(displayPath(entry->absolutePath)));
        }
        m_copyList->show();
    }

    katla::GtkApplication& m_application;
    std::string m_path;
    bool m_scanStarted {false};
    DuplicateGroups m_groups;

    std::shared_ptr<katla::GtkWindowImpl> m_window;
    std::shared_ptr<katla::GtkTextImpl> m_status;
    std::shared_ptr<katla::GtkListView> m_groupList;
    std::shared_ptr<katla::GtkListView> m_copyList;
};

} // namespace

int main(int argc, char* argv[])
{
    if (argc > 2 || (argc == 2 && argv[1][0] == '-')) {
        katla::printError("Usage: backer-gtk [directory]\n\nShows the duplicate directories in a directory, by default the current one.");
        return EXIT_FAILURE;
    }
    std::string path = argc == 2 ? argv[1] : std::filesystem::current_path().string();

    // Don't pass on the directory, GTK would try to open it as a document
    katla::GtkApplication gtkApplication;
    gtkApplication.init(1, argv, "Backer");

    // Otherwise a second window for another directory would only activate the first one
    g_application_set_flags(g_application_get_default(), G_APPLICATION_NON_UNIQUE);

    MainWindow mainWindow(gtkApplication, path);
    gtkApplication.onStartup([&mainWindow]() { mainWindow.create(); });
    gtkApplication.onActivate([&mainWindow]() { mainWindow.showAndScan(); });

    return gtkApplication.run();
}
