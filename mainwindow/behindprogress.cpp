#include "behindprogress.hpp"

#include "mainwindow.hpp"

#include <QEventLoop>
#include <QFutureWatcher>
#include <QProgressDialog>
#include <QtConcurrent/QtConcurrentRun>

#include <memory>

using Token = Platemaker::Infrastructure::CancellationToken;

//! The progress bar counts in these steps, whatever the job counts by — an int cannot hold every package's bytes.
static constexpr int k_progressSteps = 1000;

Outcome behindProgress(QWidget *parent, const QString &label,
                       std::function<bool(const Progress &, const Token *)> job)
{
    QProgressDialog progress(label, MainWindow::tr("Cancel"), 0, k_progressSteps, parent);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.setValue(0);

    auto cancel = std::make_shared<Token>();
    QObject::connect(&progress, &QProgressDialog::canceled, &progress, [cancel] { cancel->cancel(); });

    // The dialog outlives the worker (the loop below waits for it), and a call still queued when the dialog
    // goes is dropped with it, so a plain pointer is enough.
    QProgressDialog        *bar = &progress;
    QFutureWatcher<Outcome> watcher;
    QEventLoop              wait;
    QObject::connect(&watcher, &QFutureWatcher<Outcome>::finished, &wait, &QEventLoop::quit);
    watcher.setFuture(QtConcurrent::run([job = std::move(job), cancel, bar]() {
        Outcome out;
        try {
            out.finished = job(
                [bar](std::uint64_t done, std::uint64_t total) {
                    const int step = total == 0 ? k_progressSteps
                                                : static_cast<int>(done * k_progressSteps / total);
                    QMetaObject::invokeMethod(bar, [bar, step] { bar->setValue(step); }, Qt::QueuedConnection);
                },
                cancel.get());
        } catch (const std::exception &e) {
            out.error = QString::fromUtf8(e.what());
        }
        return out;
    }));
    wait.exec();
    progress.reset();
    return watcher.result();
}
