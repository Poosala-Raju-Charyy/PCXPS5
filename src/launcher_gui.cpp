#include "pcxps5/elf64_loader.h"
#include "pcxps5/host_system_services.h"
#include "pcxps5/vulkan_backend.h"

#include <QApplication>
#include <QFileDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QWidget>

#include <filesystem>
#include <memory>
#include <string>

namespace {

std::filesystem::path filesystem_path(const QString& path) {
    const auto utf8 = path.toUtf8();
    const auto* begin = reinterpret_cast<const char8_t*>(utf8.constData());
    return std::filesystem::path(
        std::u8string(begin, begin + utf8.size()));
}

QString hex_value(std::uint64_t value) {
    return QStringLiteral("0x%1").arg(value, 0, 16);
}

class LauncherWindow final : public QMainWindow {
public:
    LauncherWindow() {
        setWindowTitle(QStringLiteral("PCXPS5 Experimental Launcher"));
        resize(900, 650);

        auto* central = new QWidget(this);
        auto* layout = new QVBoxLayout(central);
        auto* heading = new QLabel(
            QStringLiteral("PCXPS5 — Experimental compatibility research"),
            central);
        QFont heading_font = heading->font();
        heading_font.setPointSize(16);
        heading_font.setBold(true);
        heading->setFont(heading_font);
        layout->addWidget(heading);

        auto* description = new QLabel(
            QStringLiteral(
                "Inspect supported ELF64 images and check host services. "
                "This build does not execute PS5 titles."),
            central);
        description->setWordWrap(true);
        layout->addWidget(description);

        auto* file_row = new QHBoxLayout();
        file_path_ = new QLineEdit(central);
        file_path_->setPlaceholderText(
            QStringLiteral("Choose an unencrypted x86-64 ELF64 image"));
        auto* browse = new QPushButton(QStringLiteral("Browse…"), central);
        auto* inspect = new QPushButton(QStringLiteral("Inspect ELF64"), central);
        file_row->addWidget(file_path_, 1);
        file_row->addWidget(browse);
        file_row->addWidget(inspect);
        layout->addLayout(file_row);

        auto* details = new QFormLayout();
        image_type_ = new QLabel(QStringLiteral("—"), central);
        entry_point_ = new QLabel(QStringLiteral("—"), central);
        segment_count_ = new QLabel(QStringLiteral("—"), central);
        relocation_count_ = new QLabel(QStringLiteral("—"), central);
        details->addRow(QStringLiteral("Image type"), image_type_);
        details->addRow(QStringLiteral("Entry point"), entry_point_);
        details->addRow(QStringLiteral("Loadable segments"), segment_count_);
        details->addRow(QStringLiteral("RELA relocations"), relocation_count_);
        layout->addLayout(details);

        segments_ = new QTableWidget(0, 5, central);
        segments_->setHorizontalHeaderLabels(
            {QStringLiteral("Virtual address"), QStringLiteral("File bytes"),
             QStringLiteral("Memory bytes"), QStringLiteral("Flags"),
             QStringLiteral("Alignment")});
        segments_->horizontalHeader()->setSectionResizeMode(
            QHeaderView::Stretch);
        segments_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        segments_->setSelectionBehavior(QAbstractItemView::SelectRows);
        layout->addWidget(segments_, 1);

        auto* actions = new QHBoxLayout();
        auto* launch = new QPushButton(
            QStringLiteral("Launch title (not implemented)"), central);
        launch->setEnabled(false);
        launch->setToolTip(
            QStringLiteral("Title execution and Orbis ABI support are not implemented."));
        auto* vulkan = new QPushButton(QStringLiteral("Check Vulkan"), central);
        auto* services =
            new QPushButton(QStringLiteral("Check host services"), central);
        actions->addWidget(launch);
        actions->addStretch();
        actions->addWidget(services);
        actions->addWidget(vulkan);
        layout->addLayout(actions);

        status_ = new QLabel(QStringLiteral("Vulkan: not checked"), central);
        layout->addWidget(status_);
        log_ = new QTextEdit(central);
        log_->setReadOnly(true);
        log_->setPlaceholderText(QStringLiteral("Activity and diagnostics"));
        layout->addWidget(log_);
        setCentralWidget(central);

        connect(browse, &QPushButton::clicked, this, [this] {
            const auto selected = QFileDialog::getOpenFileName(
                this,
                QStringLiteral("Select ELF64 image"),
                file_path_->text(),
                QStringLiteral("ELF64 images (*.elf *.bin);;All files (*)"));
            if (!selected.isEmpty()) {
                file_path_->setText(selected);
                inspect_image();
            }
        });
        connect(inspect, &QPushButton::clicked, this, [this] {
            inspect_image();
        });
        connect(vulkan, &QPushButton::clicked, this, [this] {
            check_vulkan();
        });
        connect(services, &QPushButton::clicked, this, [this] {
            check_host_services();
        });
    }

private:
    void inspect_image() {
        const auto selected_path = file_path_->text().trimmed();
        if (selected_path.isEmpty()) {
            QMessageBox::information(
                this, QStringLiteral("No image selected"),
                QStringLiteral("Choose an ELF64 file to inspect."));
            return;
        }

        const auto loaded =
            pcxps5::load_elf64_file(filesystem_path(selected_path));
        if (!loaded.image) {
            clear_image_details();
            const auto message =
                QString::fromStdString(loaded.error);
            log_->append(QStringLiteral("ELF inspection failed: %1").arg(message));
            QMessageBox::warning(
                this, QStringLiteral("ELF inspection failed"), message);
            return;
        }

        const auto& image = *loaded.image;
        image_type_->setText(
            image.position_independent
                ? QStringLiteral("ELF64 x86-64 ET_DYN")
                : QStringLiteral("ELF64 x86-64 ET_EXEC"));
        entry_point_->setText(hex_value(image.entry_point));
        segment_count_->setText(QString::number(image.segments.size()));
        relocation_count_->setText(QString::number(image.relocations.size()));
        segments_->setRowCount(static_cast<int>(image.segments.size()));
        for (std::size_t index = 0; index < image.segments.size(); ++index) {
            const auto& segment = image.segments[index];
            const auto row = static_cast<int>(index);
            const QString flags = QStringLiteral("%1%2%3")
                .arg((segment.flags & 4U) != 0 ? QLatin1Char('R') : QLatin1Char('-'))
                .arg((segment.flags & 2U) != 0 ? QLatin1Char('W') : QLatin1Char('-'))
                .arg((segment.flags & 1U) != 0 ? QLatin1Char('X') : QLatin1Char('-'));
            segments_->setItem(row, 0, new QTableWidgetItem(
                hex_value(segment.virtual_address)));
            segments_->setItem(row, 1, new QTableWidgetItem(
                QString::number(segment.file_size)));
            segments_->setItem(row, 2, new QTableWidgetItem(
                QString::number(segment.memory_size)));
            segments_->setItem(row, 3, new QTableWidgetItem(flags));
            segments_->setItem(row, 4, new QTableWidgetItem(
                QString::number(segment.alignment)));
        }
        log_->append(
            QStringLiteral("Inspected %1 (%2 segments). This stages data only; "
                           "it does not execute the image.")
                .arg(selected_path)
                .arg(image.segments.size()));
    }

    void clear_image_details() {
        image_type_->setText(QStringLiteral("—"));
        entry_point_->setText(QStringLiteral("—"));
        segment_count_->setText(QStringLiteral("—"));
        relocation_count_->setText(QStringLiteral("—"));
        segments_->setRowCount(0);
    }

    void check_vulkan() {
        if (!vulkan_) {
            vulkan_ = std::make_unique<pcxps5::VulkanBackend>();
        }
        if (vulkan_->initialize()) {
            status_->setText(
                QStringLiteral("Vulkan: initialized (host buffer and shader "
                               "operations available)"));
            log_->append(QStringLiteral("Vulkan backend initialized."));
        } else {
            const auto message = QString::fromStdString(vulkan_->error());
            status_->setText(QStringLiteral("Vulkan: unavailable"));
            log_->append(QStringLiteral("Vulkan initialization failed: %1")
                             .arg(message));
        }
    }

    void check_host_services() {
        pcxps5::OrbisSyscallDispatcher dispatcher;
        if (!pcxps5::register_host_system_services(dispatcher)) {
            log_->append(QStringLiteral("Could not register host services."));
            return;
        }

        const auto process_id =
            dispatcher.dispatch(pcxps5::OrbisService::GetProcessId);
        const auto thread_id =
            dispatcher.dispatch(pcxps5::OrbisService::GetThreadId);
        const auto yielded =
            dispatcher.dispatch(pcxps5::OrbisService::ThreadYield);
        if (!process_id.succeeded || !thread_id.succeeded || !yielded.succeeded) {
            const auto& failed = !process_id.succeeded
                ? process_id
                : (!thread_id.succeeded ? thread_id : yielded);
            log_->append(
                QStringLiteral("Host service failed: %1")
                    .arg(QString::fromStdString(failed.error)));
            return;
        }
        log_->append(
            QStringLiteral("Host services OK — process %1, thread %2.")
                .arg(process_id.value)
                .arg(thread_id.value));
    }

    QLineEdit* file_path_{nullptr};
    QLabel* image_type_{nullptr};
    QLabel* entry_point_{nullptr};
    QLabel* segment_count_{nullptr};
    QLabel* relocation_count_{nullptr};
    QTableWidget* segments_{nullptr};
    QLabel* status_{nullptr};
    QTextEdit* log_{nullptr};
    std::unique_ptr<pcxps5::VulkanBackend> vulkan_;
};

} // namespace

int main(int argc, char* argv[]) {
    QApplication application(argc, argv);
    QApplication::setApplicationName(QStringLiteral("PCXPS5"));
    QApplication::setApplicationVersion(QStringLiteral(PCXPS5_VERSION));
    LauncherWindow window;
    window.show();
    return application.exec();
}
